// WORLD-SIMULATION-NATIVE-1: event-driven agents automation tests (source-only).
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "WorldSimNative/WorldSimNativeAgents.h"

#include <cmath>

namespace WsNativeAgentTest
{
    FString WsT(const std::string& S) { return FString(UTF8_TO_TCHAR(S.c_str())); }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWsNativeAgentsDeterminismTest,
    "Game.WorldSim.Agents.DeterministicEventDriven",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWsNativeAgentsDeterminismTest::RunTest(const FString& Parameters)
{
    using namespace WorldSimNative;
    const FWsAgentSummary A = WsAgentsRunEventDriven(40, 11);
    const FWsAgentSummary B = WsAgentsRunEventDriven(40, 11);
    TestEqual(TEXT("same state hash"), WsNativeAgentTest::WsT(A.StateHash), WsNativeAgentTest::WsT(B.StateHash));
    TestEqual(TEXT("same actions"), A.TotalActions, B.TotalActions);
    TestEqual(TEXT("same steps"), A.Steps, B.Steps);
    TestTrue(TEXT("actions > 0"), A.TotalActions > 0);
    TestTrue(TEXT("eats > 0"), A.EatCount > 0);
    TestEqual(TEXT("golden state hash"), WsNativeAgentTest::WsT(A.StateHash),
        WsNativeAgentTest::WsT("ec5e9e80b2c84fd8c490faabe40eacbd"));
    TestEqual(TEXT("golden steps"), A.Steps, static_cast<int64_t>(5556));
    TestEqual(TEXT("golden total actions"), A.TotalActions, static_cast<int64_t>(5556));
    TestEqual(TEXT("golden eats"), A.EatCount, static_cast<int64_t>(46));
    TestEqual(TEXT("golden rests"), A.RestCount, static_cast<int64_t>(24));
    TestEqual(TEXT("golden socials"), A.SocialCount, static_cast<int64_t>(14));
    TestEqual(TEXT("golden idles"), A.IdleCount, static_cast<int64_t>(5379));
    TestTrue(TEXT("golden work_s"), std::fabs(A.WorkS - 167400.0) <= 1e-9);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWsNativeAgentsBudgetTest,
    "Game.WorldSim.Agents.BudgetAndFrameCap",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWsNativeAgentsBudgetTest::RunTest(const FString& Parameters)
{
    using namespace WorldSimNative;
    const FWsAgentSummary A = WsAgentsRunEventDriven(40, 11);
    TestTrue(TEXT("AP budget"), A.MaxApSpentInADay <= WsAgentBudgetApPerDay);
    TestTrue(TEXT("frame cap"), A.MaxDecisionsInFrame <= WsAgentMaxDecisionsPerFrame);
    TestTrue(TEXT("needs >= 0"), A.NeedsMin >= 0.0);
    TestTrue(TEXT("needs <= 1"), A.NeedsMax <= 1.0);
    TestTrue(TEXT("food ledger residual"), A.FoodLedgerResidualRel <= 1e-9);
    TestTrue(TEXT("food consumed equals eats*0.5"),
        std::fabs(A.FoodConsumedKg - static_cast<double>(A.EatCount) * 0.5) <= 1e-9);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWsNativeAgentsFullTickTest,
    "Game.WorldSim.Agents.FullTickConvergenceAndThresholds",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWsNativeAgentsFullTickTest::RunTest(const FString& Parameters)
{
    using namespace WorldSimNative;
    const FWsAgentSummary Ev = WsAgentsRunEventDriven(40, 11);
    const double Dts[3] = {60.0, 10.0, 1.0};
    const double Thresholds[3] = {0.10, 0.03, 0.01};
    double Errs[3] = {0, 0, 0};
    for (int32_t i = 0; i < 3; ++i)
    {
        const FWsAgentSummary R = WsAgentsRunFullTick(40, 11, Dts[i]);
        TestTrue(TEXT("full tick AP budget"), R.MaxApSpentInADay <= WsAgentBudgetApPerDay);
        TestTrue(TEXT("full tick food residual"), R.FoodLedgerResidualRel <= 1e-9);
        const double Ea = std::fabs(static_cast<double>(R.TotalActions - Ev.TotalActions))
            / std::max(1.0, static_cast<double>(Ev.TotalActions));
        const double Ew = std::fabs(R.WorkS - Ev.WorkS) / std::max(1.0, Ev.WorkS);
        Errs[i] = std::max(Ea, Ew);
        TestTrue(TEXT("full tick error threshold"), Errs[i] <= Thresholds[i]);
        TestEqual(TEXT("step checks"), R.StepChecks,
            static_cast<int64_t>(40) * static_cast<int64_t>(std::llround(WsAgentDayS / Dts[i])));
        TestEqual(TEXT("actions equal event"), R.TotalActions, Ev.TotalActions);
    }
    TestTrue(TEXT("dt10 <= dt60"), Errs[1] <= Errs[0]);
    TestTrue(TEXT("dt1 <= dt10"), Errs[2] <= Errs[1]);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWsNativeAgentsScalingTest,
    "Game.WorldSim.Agents.ScalingAndEventBudgetRatio",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWsNativeAgentsScalingTest::RunTest(const FString& Parameters)
{
    using namespace WorldSimNative;
    const FWsAgentSummary S100 = WsAgentsRunEventDriven(100, 12);
    const FWsAgentSummary S400 = WsAgentsRunEventDriven(400, 12);
    const FWsAgentSummary S1600 = WsAgentsRunEventDriven(1600, 12);
    TestTrue(TEXT("100 < 400"), S100.Steps < S400.Steps);
    TestTrue(TEXT("400 < 1600"), S400.Steps < S1600.Steps);
    const int64_t FullChecks1600Dt10 = static_cast<int64_t>(1600)
        * static_cast<int64_t>(std::llround(WsAgentDayS / 10.0));
    TestTrue(TEXT("1600 event <= 5% of full tick dt10 checks"),
        static_cast<double>(S1600.Steps) <= 0.05 * static_cast<double>(FullChecks1600Dt10));
    for (const FWsAgentSummary* S : {&S100, &S400, &S1600})
    {
        TestTrue(TEXT("AP budget"), S->MaxApSpentInADay <= WsAgentBudgetApPerDay);
        TestTrue(TEXT("frame cap"), S->MaxDecisionsInFrame <= WsAgentMaxDecisionsPerFrame);
        TestTrue(TEXT("ledger residual"), S->FoodLedgerResidualRel <= 1e-9);
    }
    TestEqual(TEXT("scaling steps 100"), S100.Steps, static_cast<int64_t>(13875));
    TestEqual(TEXT("scaling steps 400"), S400.Steps, static_cast<int64_t>(55503));
    TestEqual(TEXT("scaling steps 1600"), S1600.Steps, static_cast<int64_t>(222058));
    TestEqual(TEXT("scaling eats 1600"), S1600.EatCount, static_cast<int64_t>(1740));
    return true;
}

#endif
