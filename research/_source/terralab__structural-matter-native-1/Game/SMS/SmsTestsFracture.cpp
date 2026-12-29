#include "SMS/SmsCriteria.h"
#include "SMS/SmsFEM.h"
#include "SMS/SmsLattice.h"
#include "SMS/SmsOracles.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSmsNativeE3FractureTest, "Game.SMS.Native.E3FixedNominalGc",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSmsNativeE3FractureTest::RunTest(const FString&)
{
    using namespace SmsNative;
    const double E = 30.0e9, Gc = 300.0e3, Sigma0 = 30.0e6, T = 1.0;
    const double W = 0.6, Ht = 0.3, XTip = 0.3, YTip = 0.15;
    const std::vector<double> DxList = {0.04, 0.025, 0.02};
    const std::vector<double> ExpectedLat = {0.683440159, 0.767059772, 0.812349801};
    std::vector<double> LatRatios;
    bool bLatThroughAll = true;
    for (std::size_t I = 0; I < DxList.size(); ++I)
    {
        const double A = DxList[I];
        const FSmsCrossingDensityResult Crossing = SmsCrossingDensityOracle(A, {90.0}, 24, 40);
        const double Nc = Crossing.Dirs.empty() ? 0.0 : Crossing.Dirs[0].MeanNcPerM;
        TestTrue(TEXT("independent lattice crossing oracle"), Nc > 0.0 && Crossing.MaxRelDiffAnalytic < 0.02);
        const FSmsLatticeFractureResult R = SmsFractureLattice(A, E, Gc, T, W, Ht, XTip, YTip, Nc, 200);
        AddInfo(FString::Printf(TEXT("SMS_E3 LAT dx=%g nodes=%d bonds=%d broken=%d events=%d through=%d limit=%d zero=%d Efrac=%.8g Wext=%.8g Uel=%.8g res_rel=%.3g Gf/Gc=%.8g actual_len=%.6g"),
            A, R.NNodes, R.NBondsInitial, R.NBondsBroken, R.Events, int(R.bThroughCrack),
            int(R.bSolverLimitReached), int(R.bZeroTangentMechanism), R.E_frac_J, R.W_ext_J, R.U_el_J,
            R.LedgerResidualRel, R.G_f_over_Gc, R.ActualBrokenLengthSum_m));
        TestTrue(TEXT("LAT source model ran"), R.bOk);
        TestFalse(TEXT("LAT through-crack NOT reached (FAIL preserved)"), R.bThroughCrack);
        TestTrue(TEXT("LAT mechanism/solver limit honest"), R.bSolverLimitReached);
        TestTrue(TEXT("LAT fixed A_nominal=0.15"), std::fabs(R.G_f_nom_Jm2 * 0.15 - R.E_frac_J) <=
            1e-9 * std::max(1.0, R.E_frac_J));
        TestTrue(TEXT("LAT improved work ledger closes"), R.LedgerResidualRel <= 1e-4);
        TestTrue(TEXT("LAT partial Gf/Gc matches source reference"),
            std::fabs(R.G_f_over_Gc - ExpectedLat[I]) < 0.03);
        LatRatios.push_back(R.G_f_over_Gc);
        if (!R.bThroughCrack) bLatThroughAll = false;
    }
    const FSmsE3SeriesVerdict LatVerdict = SmsCriteriaE3Series(LatRatios, bLatThroughAll);
    AddInfo(FString::Printf(TEXT("SMS_E3 LAT spread=%.6g mean_dev=%.6g pass=%d"),
        LatVerdict.SpreadRel, LatVerdict.MeanDevRel, int(LatVerdict.bPass)));
    TestFalse(TEXT("LAT E3 criterion FAIL preserved"), LatVerdict.bPass);
    TestTrue(TEXT("LAT partial spread >10%"), LatVerdict.SpreadRel > 0.10);

    const std::vector<double> HList = {0.05, 0.03, 0.02};
    const std::vector<double> ExpectedFem = {0.546439379, 0.387357788, 0.333996224};
    std::vector<double> FemRatios;
    bool bFemThroughAll = true;
    for (std::size_t I = 0; I < HList.size(); ++I)
    {
        const double H = HList[I];
        const FSmsFemFractureResult R = SmsFemFracture(H, E, 1.0 / 3.0, Gc, Sigma0, T,
            W, Ht, XTip, YTip, 3000, 0.08, 2e-4, 0.05, 25);
        AddInfo(FString::Printf(TEXT("SMS_E3 FEM h=%g nodes=%d elems=%d steps=%d sweeps=%d through=%d limit=%d Ediss=%.8g Wext=%.8g psi=%.8g res_rel=%.3g Gf/Gc=%.8g"),
            H, R.NNodes, R.NElems, R.Steps, R.TotalSweeps, int(R.bThroughCrack),
            int(R.bSolverLimitReached), R.E_diss_J, R.W_ext_J, R.Psi_el_final_J, R.LedgerResidualRel, R.G_f_over_Gc));
        TestTrue(TEXT("FEM source model ran"), R.bOk);
        TestFalse(TEXT("FEM through-crack NOT reached (FAIL preserved)"), R.bThroughCrack);
        TestTrue(TEXT("FEM limit/snap honest"), R.bSolverLimitReached);
        TestTrue(TEXT("FEM ledger residual <=1e-3"), R.LedgerResidualRel <= 1e-3);
        TestTrue(TEXT("FEM fixed A_nominal=0.15"), std::fabs(R.ANominal_m2 - 0.15) < 1e-12 &&
            std::fabs(R.G_f_nom_Jm2 * 0.15 - R.E_diss_J) <= 1e-9 * std::max(1.0, R.E_diss_J));
        TestTrue(TEXT("FEM partial Gf/Gc matches source reference"),
            std::fabs(R.G_f_over_Gc - ExpectedFem[I]) < 0.12);
        FemRatios.push_back(R.G_f_over_Gc);
        if (!R.bThroughCrack) bFemThroughAll = false;
    }
    const FSmsE3SeriesVerdict FemVerdict = SmsCriteriaE3Series(FemRatios, bFemThroughAll);
    AddInfo(FString::Printf(TEXT("SMS_E3 FEM spread=%.6g mean_dev=%.6g pass=%d"),
        FemVerdict.SpreadRel, FemVerdict.MeanDevRel, int(FemVerdict.bPass)));
    TestFalse(TEXT("FEM E3 criterion FAIL preserved"), FemVerdict.bPass);
    TestTrue(TEXT("FEM partial spread >10%"), FemVerdict.SpreadRel > 0.10);

    // Negative mutation paths on the frozen criterion itself.
    TestTrue(TEXT("synthetic objective series would pass"), SmsCriteriaE3Series({1.0, 0.99, 1.01}, true).bPass);
    TestFalse(TEXT("not-through series fails"), SmsCriteriaE3Series({1.0, 0.99, 1.01}, false).bPass);
    TestFalse(TEXT("10% deviation series fails"), SmsCriteriaE3Series({1.0, 0.99, 1.11}, true).bPass);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSmsNativeE3PostPeakTest, "Game.SMS.Native.E3PostPeakCandidateIsolated",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSmsNativeE3PostPeakTest::RunTest(const FString&)
{
    using namespace SmsNative;
    const FSmsFemPostPeakResult R = SmsFemPostPeakCandidate(0.05, 30.0e9, 1.0 / 3.0,
        300.0e3, 30.0e6, 1.0, 2, 1e-5, 1e-9);
    AddInfo(FString::Printf(TEXT("SMS_E3 postpeak accepted=%d rollbacks=%d newtons=%d zeroTangent=%d delta=%.6g status=%d"),
        R.AcceptedSteps, R.Rollbacks, R.Newtons, int(R.bZeroTangent), R.FinalDelta_m, int(R.Status)));
    TestTrue(TEXT("post-peak candidate ran or blocked explicitly"), R.bOk);
    TestTrue(TEXT("candidate is never PASS/runtime"),
        R.Status == ESmsStatus::ExperimentalUnverified || R.Status == ESmsStatus::Blocked ||
        R.Status == ESmsStatus::SolverFailed);
    TestFalse(TEXT("candidate excluded from runtime selection"),
        SmsSelectModel(ESmsModelKind::FemCrackBand, true, false, true).bAccepted);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSmsNativeHigh02NominalGfTest, "Game.SMS.Native.High02NominalGf",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSmsNativeHigh02NominalGfTest::RunTest(const FString&)
{
    using namespace SmsNative;
    const double A = 0.04, E = 30.0e9, Gc = 300.0e3, T = 1.0;
    const FSmsCrossingDensityResult Crossing = SmsCrossingDensityOracle(A, {90.0}, 24, 40);
    const double Nc = Crossing.Dirs[0].MeanNcPerM;
    const FSmsLatticeFractureResult R = SmsFractureLattice(A, E, Gc, T, 0.6, 0.3, 0.3, 0.15, Nc, 200);
    TestTrue(TEXT("nominal split ran"), R.bOk);
    const double ANomFixed = (0.3 - 0.15) * T;
    AddInfo(FString::Printf(TEXT("SMS_H02 A_nom=%.6g actual_len=%.6g Efrac=%.8g Gf_nom=%.8g Gf_actual_based=%.8g"),
        ANomFixed, R.ActualBrokenLengthSum_m, R.E_frac_J, R.G_f_nom_Jm2,
        R.E_frac_J / std::max(R.ActualBrokenLengthSum_m * T, 1e-12)));
    TestTrue(TEXT("A_nominal independent of dx"), std::fabs(ANomFixed - 0.15) < 1e-15);
    TestTrue(TEXT("Gf uses fixed nominal 0.15, not actual broken geometry"),
        std::fabs(R.G_f_nom_Jm2 - R.E_frac_J / 0.15) <= 1e-9 * std::max(1.0, R.E_frac_J));
    const double ActualBased = R.E_frac_J / std::max(R.ActualBrokenLengthSum_m * T, 1e-12);
    TestTrue(TEXT("actual geometry reported separately and never substituted"),
        R.ActualBrokenLengthSum_m > 0.0 && std::fabs(ActualBased - R.G_f_nom_Jm2) /
        std::max(R.G_f_nom_Jm2, 1e-12) > 0.02);
    TestFalse(TEXT("post-fracture overdrive not promoted to PASS"), R.bThroughCrack);
    TestTrue(TEXT("stops honestly at mechanism"), R.bSolverLimitReached);
    return true;
}

#endif
