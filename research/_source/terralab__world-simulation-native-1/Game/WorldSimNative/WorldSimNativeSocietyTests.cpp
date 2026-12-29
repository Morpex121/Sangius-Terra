// WORLD-SIMULATION-NATIVE-1: aggregated society/economy automation tests
// (source-only in this gate). ESTIMATE outputs never create physical mass.
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "WorldSimNative/WorldSimNativeSociety.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <string>
#include <vector>

namespace WsNativeSocietyTest
{
    FString WsT(const std::string& S) { return FString(UTF8_TO_TCHAR(S.c_str())); }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWsNativeSocietyDeterminismTest,
    "Game.WorldSim.Society.Deterministic",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWsNativeSocietyDeterminismTest::RunTest(const FString& Parameters)
{
    using namespace WorldSimNative;
    const FWsEmpireResult A = WsSocietyRunEmpire("life", 1000, 730);
    const FWsEmpireResult B = WsSocietyRunEmpire("life", 1000, 730);
    TestEqual(TEXT("same physical hash"),
        WsNativeSocietyTest::WsT(A.Physical.Find("physical_hash")->StringValue),
        WsNativeSocietyTest::WsT(B.Physical.Find("physical_hash")->StringValue));
    TestTrue(TEXT("same social estimates"), WsJsonEqual(A.SocialEstimates, B.SocialEstimates));
    TestEqual(TEXT("same transfer count"), A.TransferCount, B.TransferCount);
    TestEqual(TEXT("life 1000/730 golden hash"),
        WsNativeSocietyTest::WsT(A.Physical.Find("physical_hash")->StringValue),
        WsNativeSocietyTest::WsT("063a5045b3a3e0789b566acf3ecf73f8"));
    TestEqual(TEXT("life 1000/730 golden transfers"), A.TransferCount, static_cast<int64_t>(37));
    const FWsEmpireResult D = WsSocietyRunEmpire("death", 1000, 730);
    TestEqual(TEXT("death 1000/730 golden hash"),
        WsNativeSocietyTest::WsT(D.Physical.Find("physical_hash")->StringValue),
        WsNativeSocietyTest::WsT("51af2429a4aef6c019eff88c0d0c2023"));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWsNativeSocietyLedgerTest,
    "Game.WorldSim.Society.LedgerClosureAndTransferCap",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWsNativeSocietyLedgerTest::RunTest(const FString& Parameters)
{
    using namespace WorldSimNative;
    for (const char* Arch : {"life", "death"})
    {
        const FWsEmpireResult R = WsSocietyRunEmpire(Arch, 1000, WsSocietyHorizonDays);
        TestTrue(TEXT("transfers > 0"), R.TransferCount > 0);
        TestTrue(TEXT("transfer total > 0"), R.TransferTotalKg > 0.0);
        TestTrue(TEXT("ledger residual"), R.LedgerResidualRel <= 1e-9);
        TestTrue(TEXT("min stock"), R.MinStock >= -1e-9);
        const FWsJson* Kind = R.SocialEstimates.Find("kind");
        TestTrue(TEXT("estimate kind"), Kind && Kind->StringValue == "ESTIMATE");
        TestTrue(TEXT("estimate min"), R.SocialEstimates.Find("min")->AsDouble() >= 0.0);
        TestTrue(TEXT("estimate max"), R.SocialEstimates.Find("max")->AsDouble() <= 1.0);
        double Sum = 0.0;
        for (const auto& Tr : R.Transfers) Sum += Tr.AmountKg;
        TestTrue(TEXT("recorded transfers equal total"), std::fabs(Sum - R.TransferTotalKg) <= 1e-6);
        bool bAllBounded = true;
        for (const auto& Tr : R.Transfers) if (Tr.AmountKg > 3000.0 + 1e-9 || Tr.AmountKg < 0.0) bAllBounded = false;
        TestTrue(TEXT("transfer cap 3000 kg"), bAllBounded);
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWsNativeSocietySeparationTest,
    "Game.WorldSim.Society.PhysicalTruthSeparateFromSocialEstimates",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWsNativeSocietySeparationTest::RunTest(const FString& Parameters)
{
    using namespace WorldSimNative;
    const FWsEmpireResult A = WsSocietyRunEmpire("life", 1000, 730, false, 1.0);
    const FWsEmpireResult B = WsSocietyRunEmpire("life", 1000, 730, false, 2.5);
    TestTrue(TEXT("feedback off physical hash equal"),
        WsJsonEqual(*A.Physical.Find("physical_hash"), *B.Physical.Find("physical_hash")));
    const FWsJson* MeanA = A.SocialEstimates.Find("mean");
    const FWsJson* MeanB = B.SocialEstimates.Find("mean");
    TestFalse(TEXT("social estimates differ with weight scale"), WsJsonEqual(*MeanA, *MeanB));
    for (const FWsEmpireResult* R : {&A, &B})
    {
        TestTrue(TEXT("est min bound"), R->SocialEstimates.Find("min")->AsDouble() >= 0.0);
        TestTrue(TEXT("est max bound"), R->SocialEstimates.Find("max")->AsDouble() <= 1.0);
    }
    const FWsEmpireResult C = WsSocietyRunEmpire("life", 1000, 730, true, 1.0);
    const FWsEmpireResult D = WsSocietyRunEmpire("life", 1000, 730, true, 2.5);
    for (const FWsEmpireResult* R : {&C, &D})
    {
        TestTrue(TEXT("feedback ledger residual"), R->LedgerResidualRel <= 1e-9);
        TestTrue(TEXT("feedback min stock"), R->MinStock >= -1e-9);
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWsNativeSocietyEnsembleTest,
    "Game.WorldSim.Society.EnsembleNoHardcodedWinner32x3650",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWsNativeSocietyEnsembleTest::RunTest(const FString& Parameters)
{
    using namespace WorldSimNative;
    const FWsJson Ens = WsSocietyRunEnsemble(WsSocietyEnsembleSeeds(), WsSocietyHorizonDays);
    const FWsJson* Empires = Ens.Find("empires");
    int32_t OutcomeClasses = 0;
    const char* Classes[3] = {"collapse", "thrive", "survive_stagnant"};
    for (const char* Arch : {"life", "death"})
    {
        const FWsJson* E = Empires->Find(Arch);
        const FWsJson* OC = E->Find("outcomes");
        const int64_t Collapse = OC->Find("collapse")->IntValue;
        const int64_t Thrive = OC->Find("thrive")->IntValue;
        const int64_t Stagnant = OC->Find("survive_stagnant")->IntValue;
        TestTrue(TEXT("collapse >= 1"), Collapse >= 1);
        TestTrue(TEXT("thrive >= 1"), Thrive >= 1);
        TestEqual(TEXT("outcome sum 32"), Collapse + Thrive + Stagnant, static_cast<int64_t>(32));
        if (std::string(Arch) == "life")
        {
            TestEqual(TEXT("life collapse 8"), Collapse, static_cast<int64_t>(8));
            TestEqual(TEXT("life stagnant 22"), Stagnant, static_cast<int64_t>(22));
            TestEqual(TEXT("life thrive 2"), Thrive, static_cast<int64_t>(2));
        }
        else
        {
            TestEqual(TEXT("death collapse 20"), Collapse, static_cast<int64_t>(20));
            TestEqual(TEXT("death stagnant 10"), Stagnant, static_cast<int64_t>(10));
            TestEqual(TEXT("death thrive 2"), Thrive, static_cast<int64_t>(2));
        }
        const FWsJson* PT = E->Find("physical_truth");
        TestTrue(TEXT("worst ledger residual"), PT->Find("worst_ledger_residual_rel")->AsDouble() <= 1e-9);
        TestTrue(TEXT("min stock"), PT->Find("min_stock")->AsDouble() >= -1e-9);
        const FWsJson* SE = E->Find("social_estimates");
        const auto& Means = SE->Find("mean_across_seeds")->ObjectValue;
        const auto& Stds = SE->Find("std_across_seeds")->ObjectValue;
        for (const auto& Pair : Means)
        {
            TestTrue(TEXT("mean in [0,1]"), Pair.second.AsDouble() >= 0.0 && Pair.second.AsDouble() <= 1.0);
            TestTrue(TEXT("std >= 0"), Stds.at(Pair.first).AsDouble() >= 0.0);
        }
    }
    for (const char* Arch : {"life", "death"})
    {
        const FWsJson* OC = Empires->Find(Arch)->Find("outcomes");
        for (const char* C : Classes) if (OC->Find(C)->IntValue > 0) ++OutcomeClasses;
    }
    TestTrue(TEXT("at least 2 outcome classes"), OutcomeClasses >= 2);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWsNativeSocietyCostTest,
    "Game.WorldSim.Society.CostIndependentOfPopulation",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWsNativeSocietyCostTest::RunTest(const FString& Parameters)
{
    using namespace WorldSimNative;
    auto Timed = [](double Pop) -> std::pair<FWsCostProbeResult, double>
    {
        WsSocietyCostProbe(Pop, WsSocietyHorizonDays, 1000); // warm-up
        std::vector<double> Times;
        FWsCostProbeResult Out;
        for (int32_t i = 0; i < 3; ++i)
        {
            const auto T0 = std::chrono::steady_clock::now();
            Out = WsSocietyCostProbe(Pop, WsSocietyHorizonDays, 1000);
            const auto T1 = std::chrono::steady_clock::now();
            Times.push_back(std::chrono::duration<double>(T1 - T0).count());
        }
        std::sort(Times.begin(), Times.end());
        return {Out, Times[1]};
    };
    const auto R1 = Timed(100000.0);
    const auto R2 = Timed(100000000.0);
    TestEqual(TEXT("op count equal"), R1.first.OpCount, R2.first.OpCount);
    TestEqual(TEXT("op count is provinces*days"), R1.first.OpCount,
        static_cast<int64_t>(WsSocietyProvincesPerEmpire) * static_cast<int64_t>(WsSocietyHorizonDays));
    TestTrue(TEXT("ledger 1e5"), R1.first.LedgerResidualRel <= 1e-9);
    TestTrue(TEXT("ledger 1e8"), R2.first.LedgerResidualRel <= 1e-9);
    const double Ratio = std::max(R1.second, R2.second) / std::max(1e-9, std::min(R1.second, R2.second));
    TestTrue(TEXT("wall time ratio <= 5x"), Ratio <= 5.0);
    return true;
}

#endif
