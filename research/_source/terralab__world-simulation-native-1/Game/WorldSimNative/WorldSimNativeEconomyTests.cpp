// WORLD-SIMULATION-NATIVE-1: economy network automation tests (source-only).
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "WorldSimNative/WorldSimNativeEconomy.h"
#include "WorldSimNative/WorldSimNativeJson.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>
#include <vector>

namespace WsNativeEconTest
{
    FString WsT(const std::string& S) { return FString(UTF8_TO_TCHAR(S.c_str())); }

    double TotalSourceKg(const WorldSimNative::FWsEconResult& R)
    {
        double Sum = 0.0;
        for (const auto& Pair : R.Sim.Ledger) Sum += Pair.second.SourceIn;
        return Sum;
    }

    bool LoadFixtureText(const TCHAR* Name, std::string& Out)
    {
        TArray<uint8> Bytes;
        const FString Path = FPaths::ProjectDir() / TEXT("docs/WORLD-SIMULATION-NATIVE-1/fixtures") / Name;
        if (!FFileHelper::LoadFileToArray(Bytes, *Path) || Bytes.Num() <= 0) return false;
        Out.assign(reinterpret_cast<const char*>(Bytes.GetData()), static_cast<size_t>(Bytes.Num()));
        return true;
    }

    bool Conserved(const WorldSimNative::FWsEconResult& R)
    {
        return R.Residual.WorstRel <= 1e-9 && R.Residual.TotalMassResidualRel <= 1e-9
            && R.Residual.MinStock >= -1e-12;
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWsNativeEconomyTankTest,
    "Game.WorldSim.Economy.SingleTankEventVsAnalytic",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWsNativeEconomyTankTest::RunTest(const FString& Parameters)
{
    using namespace WorldSimNative;
    const double Cases[4][4] = {
        {100.0, 2.0, 1.0, 50.0}, {10.0, 0.5, 2.0, 30.0},
        {0.0, 1.0, 1.0, 100.0}, {5.0, 1.0, 3.0, 2.0}
    };
    for (const auto& C : Cases)
    {
        const FWsEconNetwork Net = WsEconSingleTankNetwork(C[0], C[1], C[2], C[3]);
        bool bOk = false; std::string Err;
        const FWsEconResult R = WsEconSimulateEventDriven(Net, -1.0, bOk, Err);
        TestTrue(TEXT("event sim ok"), bOk);
        const FWsTankAnalytic A = WsEconSingleTankAnalytic(C[0], C[1], C[2], C[3]);
        const double Scale = std::max(1.0, A.CumIn + C[0]);
        TestTrue(TEXT("stock matches analytic"), std::fabs(R.Sim.Stocks.at("water") - A.Stock) / Scale <= 1e-9);
        TestTrue(TEXT("sink matches analytic"), std::fabs(R.Sim.Ledger.at("water").SinkOut - A.CumOut) / Scale <= 1e-9);
        TestTrue(TEXT("source matches analytic"), std::fabs(R.Sim.Ledger.at("water").SourceIn - A.CumIn) / Scale <= 1e-9);
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWsNativeEconomyMassTest,
    "Game.WorldSim.Economy.MassConservationEventDriven",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWsNativeEconomyMassTest::RunTest(const FString& Parameters)
{
    using namespace WorldSimNative;
    using namespace WsNativeEconTest;
    const FWsEconNetwork Net = WsEconMakeDefaultNetwork();
    bool bOk = false; std::string Err;
    const FWsEconResult R = WsEconSimulateEventDriven(Net, -1.0, bOk, Err);
    TestTrue(TEXT("event sim ok"), bOk);
    TestTrue(TEXT("conserved"), Conserved(R));
    TestEqual(TEXT("steps 4"), R.Sim.Steps, static_cast<int64_t>(4));
    TestEqual(TEXT("event state hash"), WsT(R.StateHash), WsT("4197815f75a574d43fb0f8b273be47e0"));
    TestTrue(TEXT("flour 43200"), std::fabs(R.Sim.Stocks.at("flour") - 43200.0) <= 1e-6);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWsNativeEconomyFullTickTest,
    "Game.WorldSim.Economy.FullTickConvergenceAndThresholds",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWsNativeEconomyFullTickTest::RunTest(const FString& Parameters)
{
    using namespace WorldSimNative;
    using namespace WsNativeEconTest;
    const FWsEconNetwork Net = WsEconMakeDefaultNetwork();
    bool bOk = false; std::string Err;
    const FWsEconResult Oracle = WsEconSimulateEventDriven(Net, -1.0, bOk, Err);
    const double TotalSource = TotalSourceKg(Oracle);
    const double Dts[5] = {3600.0, 600.0, 60.0, 10.0, 1.0};
    const double Thresholds[5] = {1e-2, 2e-3, 3e-4, 5e-5, 1e-5};
    double Errors[5] = {0, 0, 0, 0, 0};
    for (int32_t i = 0; i < 5; ++i)
    {
        const FWsEconResult R = WsEconSimulateFullTick(Net, Dts[i], -1.0, bOk, Err);
        TestTrue(TEXT("full tick ok"), bOk);
        TestTrue(TEXT("conserved"), Conserved(R));
        Errors[i] = WsEconRelErrorVsOracle(R, Oracle, TotalSource);
        TestTrue(TEXT("threshold"), Errors[i] <= Thresholds[i]);
        TestEqual(TEXT("steps horizon/dt"), R.Sim.Steps,
            static_cast<int64_t>(std::llround(Net.HorizonS / Dts[i])));
    }
    for (int32_t i = 0; i < 4; ++i) TestTrue(TEXT("error strictly decreases"), Errors[i] > Errors[i + 1]);
    const int64_t Full1Steps = static_cast<int64_t>(std::llround(Net.HorizonS));
    TestTrue(TEXT("event steps <= 100"), Oracle.Sim.Steps <= 100);
    TestTrue(TEXT("event >= 1000x fewer"), Full1Steps / Oracle.Sim.Steps >= 1000);
    const double AggDts[3] = {3600.0, 21600.0, 86400.0};
    for (double Dt : AggDts)
    {
        const FWsEconResult R = WsEconSimulateFullTick(Net, Dt, -1.0, bOk, Err);
        TestTrue(TEXT("aggregated conserved"), Conserved(R));
        TestTrue(TEXT("aggregated steps <= 1000"), R.Sim.Steps <= 1000);
        TestTrue(TEXT("aggregated >= 100x fewer"), Full1Steps / R.Sim.Steps >= 100);
    }
    const FWsEconResult Agg = WsEconSimulateFullTick(Net, 3600.0, -1.0, bOk, Err);
    TestTrue(TEXT("aggregated 3600 error <= 1e-2"), WsEconRelErrorVsOracle(Agg, Oracle, TotalSource) <= 1e-2);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWsNativeEconomyCausalTest,
    "Game.WorldSim.Economy.CausalDeficitTrace",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWsNativeEconomyCausalTest::RunTest(const FString& Parameters)
{
    using namespace WorldSimNative;
    const FWsEconNetwork Net = WsEconMakeDefaultNetwork();
    bool bOk = false; std::string Err;
    const FWsEconResult Oracle = WsEconSimulateEventDriven(Net, -1.0, bOk, Err);
    const FWsCausalTrace Trace = WsEconCausalTrace(Net, Oracle.Sim);
    TestEqual(TEXT("root cause"), WsT(Trace.RootCause), WsT("grain_field"));
    const std::vector<std::string> ExpectedPath = {"bread_ration_sink", "bakery", "mill", "grain_field"};
    TestTrue(TEXT("path"), Trace.Path == ExpectedPath);
    TestTrue(TEXT("sink deficit 32400"), std::fabs(Trace.SinkDeficitKg - 32400.0) <= 1e-6);
    TestTrue(TEXT("converted grain 43200"), std::fabs(Trace.ConvertedGrainKg - 43200.0) <= 1e-6);
    TestTrue(TEXT("deficit start 207360"), Trace.bHasDeficitStart
        && std::fabs(Trace.DeficitStartS - 207360.0) <= 1e-6);
    TestTrue(TEXT("attribution complete"), Trace.bAttributionComplete);
    TestTrue(TEXT("shortfall >= converted"), Trace.ObservedSourceShortfallKg >= Trace.ConvertedGrainKg);
    TestTrue(TEXT("conversion identity"), std::fabs(Trace.ConvertedGrainKg * 0.75 - Trace.SinkDeficitKg) <= 1e-6);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWsNativeEconomyTransitionTest,
    "Game.WorldSim.Economy.TransitionNoDoubleCount",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWsNativeEconomyTransitionTest::RunTest(const FString& Parameters)
{
    using namespace WorldSimNative;
    using namespace WsNativeEconTest;
    const double Horizon = 86400.0;
    const FWsEconNetwork Net = WsEconMakeDefaultNetwork(Horizon);
    bool bOk = false; std::string Err;
    const FWsEconResult Oracle = WsEconSimulateEventDriven(Net, Horizon, bOk, Err);
    TestTrue(TEXT("oracle ok"), bOk);
    const double TotalSource = TotalSourceKg(Oracle);
    std::string Raw;
    TestTrue(TEXT("transition fixture loaded"), LoadFixtureText(TEXT("transition_schedules.json"), Raw));
    FWsJson Fixture;
    std::string ParseErr;
    TestTrue(TEXT("fixture parses"), WsParseJsonStrict(Raw, Fixture, ParseErr));
    const auto& Bounds = Fixture.Find("bounds")->ArrayValue;
    const auto& Trials = Fixture.Find("trial_modes")->ArrayValue;
    TestEqual(TEXT("cut count"), static_cast<int32_t>(Bounds.size()), 21);
    TestEqual(TEXT("trial count"), static_cast<int32_t>(Trials.size()), 20);
    double WorstErr = 0.0;
    double WorstLedger = 0.0;
    double WorstClock = 0.0;
    int32_t ActiveIntervals = 0, EventIntervals = 0;
    for (int32_t Trial = 0; Trial < 20; ++Trial)
    {
        const auto& Modes = Trials[Trial].ArrayValue;
        FWsEconSim Sim;
        Sim.Init(Net);
        for (size_t i = 0; i + 1 < Bounds.size(); ++i)
        {
            const double T1 = Bounds[i + 1].AsDouble();
            const bool bActive = Modes[i].StringValue == "active";
            if (bActive) { ++ActiveIntervals; Sim.AdvanceActive(T1, 1.0, bOk, Err); }
            else { ++EventIntervals; Sim.AdvanceEvent(T1, bOk, Err); }
            TestTrue(TEXT("advance ok"), bOk);
            WorstClock = std::max(WorstClock, std::fabs(Sim.TimeS - T1));
            TestTrue(TEXT("time matches bound"), std::fabs(Sim.TimeS - T1) <= 1e-9);
        }
        FWsEconResult R;
        R.Sim = Sim;
        R.Residual = WsEconLedgerResidual(Net, Sim.Stocks, Sim.Ledger);
        R.StateHash = Sim.StateHash();
        TestTrue(TEXT("horizon reached"), std::fabs(R.Sim.TimeS - Horizon) <= 1e-9);
        TestTrue(TEXT("integrated horizon"), std::fabs(R.Sim.TotalIntegratedS - Horizon) <= 1e-9);
        TestTrue(TEXT("transition conserved"), Conserved(R));
        WorstLedger = std::max(WorstLedger, R.Residual.WorstRel);
        WorstErr = std::max(WorstErr, WsEconRelErrorVsOracle(R, Oracle, TotalSource));
    }
    TestTrue(TEXT("worst clock error <= 1e-12"), WorstClock <= 1e-12);
    TestTrue(TEXT("worst transition error <= 1e-3"), WorstErr <= 1e-3);
    TestTrue(TEXT("worst transition error matches RD raw scale"), WorstErr <= 1.2e-5);
    TestTrue(TEXT("worst ledger residual <= 1e-9"), WorstLedger <= 1e-9);
    TestEqual(TEXT("active intervals"), ActiveIntervals, 130);
    TestEqual(TEXT("event intervals"), EventIntervals, 270);
    return true;
}

#endif
