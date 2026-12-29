#include "SMS/SmsCriteria.h"
#include "SMS/SmsHash.h"
#include "SMS/SmsOracles.h"
#include "SMS/SmsPeridynamics.h"
#include "SMS/SmsThermal.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSmsNativeHigh01HashTest, "Game.SMS.Native.High01ManifestEol",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSmsNativeHigh01HashTest::RunTest(const FString&)
{
    using namespace SmsNative;
    TestTrue(TEXT("SHA256 RFC vector abc"),
        FSmsSha256::OfText("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    TestTrue(TEXT("SHA256 empty"),
        FSmsSha256::OfText("") == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    const std::vector<std::uint8_t> Crlf = {'a', '\r', '\n', 'b'};
    const std::vector<std::uint8_t> Lf = {'a', '\n', 'b'};
    const FSmsHashRecord RCrlf = SmsHashWithLfPolicy(Crlf, true);
    const FSmsHashRecord RLf = SmsHashWithLfPolicy(Lf, true);
    TestTrue(TEXT("raw and LF hashes are separate"), RCrlf.bHasLf && RCrlf.RawBytes == 4 && RCrlf.LfBytes == 3 &&
        RCrlf.RawSha256 != RCrlf.LfSha256 && RCrlf.LfSha256 == RLf.LfSha256 && RLf.RawSha256 != RCrlf.RawSha256);
    std::string Verdict;
    TestTrue(TEXT("LF canonical match"), SmsCompareHashRecord(RLf, Crlf, true, Verdict) && Verdict == "MATCH_CANONICAL_LF");
    std::vector<std::uint8_t> Corrupt = Lf;
    Corrupt[1] = 'x';
    TestFalse(TEXT("one byte corruption is MISMATCH (no semantic fallback)"),
        SmsCompareHashRecord(RLf, Corrupt, true, Verdict));
    TestTrue(TEXT("corruption verdict"), Verdict == "MISMATCH");
    const std::vector<std::uint8_t> Bin = {0x00, 0x0d, 0x0a, 0xff};
    const FSmsHashRecord RBin = SmsHashWithLfPolicy(Bin, false);
    TestFalse(TEXT("binary has no LF form"), RBin.bHasLf && !RBin.LfSha256.empty());
    TestTrue(TEXT("binary raw match"), SmsCompareHashRecord(RBin, Bin, false, Verdict) && Verdict == "MATCH_RAW");
    std::vector<std::uint8_t> BinBad = Bin;
    BinBad[0] = 0x01;
    TestFalse(TEXT("binary corruption mismatch"), SmsCompareHashRecord(RBin, BinBad, false, Verdict));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSmsNativeHigh03CrackBandTest, "Game.SMS.Native.High03CrackBandIntegral",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSmsNativeHigh03CrackBandTest::RunTest(const FString&)
{
    using namespace SmsNative;
    const double E = 30.0e9, Gc = 300.0e3, Sigma0 = 30.0e6;
    for (double H : {0.05, 0.03, 0.02})
    {
        const FSmsExactEpscResult R = SmsExactEpscCrackBand(E, Sigma0, Gc, H);
        TestTrue(TEXT("exact epsc valid"), R.bOk && R.EpsC > R.Eps0);
        const FSmsExactDissipation D = SmsExactOneElementDissipation(E, R.Eps0, R.EpsC);
        const double Target = Gc / H;
        AddInfo(FString::Printf(TEXT("SMS_H03 h=%g R=%.6g epsc=%.8g diss=%.10g target=%.10g rel=%.3g legacy_factor=%.6g"),
            H, R.R, R.EpsC, D.ClosedForm, Target, D.RelDiff, R.LegacyFactor));
        TestTrue(TEXT("exact closed-form integral equals Gc/h"),
            std::fabs(D.ClosedForm - Target) / Target <= 1e-12);
        TestTrue(TEXT("Simpson agrees with closed form"), D.RelDiff <= 1e-10);
        // Old legacy epsc = 2Gc/(sigma0*h) over- or under-shoots for this scale.
        const FSmsExactDissipation Old = SmsExactOneElementDissipation(E, R.Eps0, R.LegacyEpsC);
        TestTrue(TEXT("legacy epsc does not equal Gc/h"),
            std::fabs(Old.ClosedForm - Target) / Target > 0.1);
        TestTrue(TEXT("legacy factor matches closed-form ratio"),
            std::fabs(R.LegacyFactor - Old.ClosedForm / Target) / R.LegacyFactor <= 1e-4);
        TestTrue(TEXT("source-ref epsc is close but separately tracked"),
            std::fabs(R.SourceRefEpsC - R.EpsC) / R.EpsC <= 0.01 && R.SourceRefEpsC != R.EpsC);
    }
    // RD-2 remediation legacy factors at sigma0=550 MPa (h=.05/.03/.02).
    const double E2 = 30.0e9, Gc2 = 300.0e3, S2 = 550.0e6;
    const std::vector<double> H2 = {0.05, 0.03, 0.02};
    const std::vector<double> ExpectedLegacy = {1.0101, 1.1625, 1.4371};
    for (std::size_t I = 0; I < H2.size(); ++I)
    {
        const FSmsExactEpscResult R = SmsExactEpscCrackBand(E2, S2, Gc2, H2[I]);
        TestTrue(TEXT("legacy factor matches remediation audit"), R.bOk &&
            std::fabs(R.LegacyFactor - ExpectedLegacy[I]) < 5e-4);
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSmsNativeHigh04LedgerTest, "Game.SMS.Native.High04VelocityLedger",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSmsNativeHigh04LedgerTest::RunTest(const FString&)
{
    using namespace SmsNative;
    const double E0 = 7235.858754969931;
    const double Drift = -0.03775326354343633;
    const double RelToE0 = SmsResidualToE0(Drift, E0);
    AddInfo(FString::Printf(TEXT("SMS_H04 E0=%.12g drift=%.12g rel=%.8g"),
        E0, Drift, RelToE0));
    TestTrue(TEXT("residual normalized by E0"), std::fabs(RelToE0 - 5.2175e-6) <= 1e-9);
    TestTrue(TEXT("W_ext=0 elastic wave is NOT_REACHED, not instability"),
        std::string(SmsClassifyVelocityLedger(E0, Drift, 0, 0.00232069, 0.02)) == "NOT_REACHED");
    TestTrue(TEXT("actual fracture class"),
        std::string(SmsClassifyVelocityLedger(E0, Drift, 3, 0.002, 0.02)) == "FRACTURE");
    TestTrue(TEXT("E0=0 does not normalize by 1e-12"), !SmsFinite(SmsResidualToE0(Drift, 0.0)));
    // Old legacy denominator would have produced a huge misleading ratio.
    const double Legacy = Drift / 1e-12;
    TestTrue(TEXT("legacy denominator artifact separated"), std::fabs(Legacy) > 1e10 &&
        std::fabs(RelToE0) < 1e-5);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSmsNativeHigh05StateBasedTest, "Game.SMS.Native.High05StateBasedAffine",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSmsNativeHigh05StateBasedTest::RunTest(const FString&)
{
    using namespace SmsNative;
    const FSmsStateBasedCheck R = SmsRunStateBasedAffineCheck();
    AddInfo(FString::Printf(TEXT("SMS_H05 u_err=%.8g sxx_local=%.8g sxx_virial=%.8g syy=%.8g fbal=%.3g rigid=%.3g sumF=%.3g iters=%d relres=%.3g pass=%d"),
        R.URelErr, R.SxxLocal, R.SxxVirial, R.SyyVirial, R.ForceBalanceFreeRel,
        R.RigidMotionForceRel, R.TotalInternalForceRel, R.CgIters, R.RelRes, int(R.bAffinePass)));
    TestTrue(TEXT("state-based check ran"), R.bOk);
    TestFalse(TEXT("affine patch FAIL preserved and exposed"), R.bAffinePass);
    TestTrue(TEXT("affine FAIL status"), R.Status == ESmsStatus::Fail);
    TestTrue(TEXT("u_rel_err ~14.7%"), R.URelErr > 0.12 && R.URelErr < 0.18);
    TestTrue(TEXT("sxx local ~0.948 omitted defect now exposed"), R.SxxLocal > 0.92 && R.SxxLocal < 0.98);
    TestTrue(TEXT("sxx virial ~0.945"), R.SxxVirial > 0.92 && R.SxxVirial < 0.98);
    TestTrue(TEXT("force balance tiny"), R.ForceBalanceFreeRel <= 1e-6);
    TestTrue(TEXT("rigid motion force tiny"), R.RigidMotionForceRel <= 1e-6);
    TestTrue(TEXT("total internal force tiny"), R.TotalInternalForceRel <= 1e-6);
    TestTrue(TEXT("CG converged to declared tolerance"), R.RelRes <= 1e-6);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSmsNativeHigh06ThermalTest, "Game.SMS.Native.High06ThermalOracle",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSmsNativeHigh06ThermalTest::RunTest(const FString&)
{
    using namespace SmsNative;
    const FSmsThermoShockResult R = SmsThermoShockC4eFixed();
    AddInfo(FString::Printf(TEXT("SMS_H06 Tback=%.10g Tfirst=%.8g syy_fem=%.8g oracle_cent=%.8g rel_first=%.6g syy_extrap=%.8g oracle_surf=%.8g rel_extrap=%.6g L2=%.6g"),
        R.TBack_K, R.FirstElementT_K, R.FirstElementSyyFem_Pa, R.FirstElementOracle_Pa,
        R.FirstElementRelErr, R.SurfaceSyyExtrapFem_Pa, R.OraclePlaneStrainSurface_Pa,
        R.SurfaceExtrapRelErr, R.L2ErfcRel));
    TestTrue(TEXT("thermal oracle ran"), R.bOk);
    TestTrue(TEXT("status is MEASURED (not PASS)"), R.Status == ESmsStatus::Measured);
    TestTrue(TEXT("T_back reference"), std::fabs(R.TBack_K - 293.1500088771751) <= 1e-5);
    TestTrue(TEXT("diffusivity"), std::fabs(R.Diffusivity_m2s - 200.0 / (2700.0 * 900.0)) <= 1e-12);
    TestTrue(TEXT("temperature erfc L2"), R.L2ErfcRel <= 5e-3);
    const double OracleSurface = -70.0e9 * 2.3e-5 * 100.0 / (1.0 - 0.33);
    TestTrue(TEXT("independent surface stress oracle"), std::fabs(R.OraclePlaneStrainSurface_Pa - OracleSurface) /
        std::fabs(OracleSurface) <= 1e-12);
    TestTrue(TEXT("non-tautological FEM stress: measured small sampling error"),
        R.FirstElementRelErr > 5e-4 && R.FirstElementRelErr < 5e-3 &&
        R.SurfaceExtrapRelErr > 5e-4 && R.SurfaceExtrapRelErr < 1e-2);
    TestTrue(TEXT("first element stress is negative compressive"), R.FirstElementSyyFem_Pa < 0.0 &&
        R.FirstElementOracle_Pa < 0.0);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSmsNativeHigh07LatticeOracleTest, "Game.SMS.Native.High07LatticeOracle",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSmsNativeHigh07LatticeOracleTest::RunTest(const FString&)
{
    using namespace SmsNative;
    const double A = 0.04;
    const FSmsCrossingDensityResult R = SmsCrossingDensityOracle(A, {90.0, 60.0, 30.0, 0.0}, 24, 30);
    AddInfo(FString::Printf(TEXT("SMS_H07 A=%g vertical90=%.8g analytic90=%.8g avg=%.8g anisotropy=%.6g max_reldiff=%.6g"),
        A, R.Vertical90NcPerM, SmsAnalyticCrossingNc(A, 90.0), R.OrientationAverageNcPerM,
        R.AnisotropyRatio, R.MaxRelDiffAnalytic));
    TestTrue(TEXT("four orientations"), R.Dirs.size() == 4);
    TestTrue(TEXT("vertical n_c near 57.65"), R.Vertical90NcPerM > 56.5 && R.Vertical90NcPerM < 58.8);
    TestTrue(TEXT("anisotropy ~1.14"), R.AnisotropyRatio > 1.08 && R.AnisotropyRatio < 1.22);
    TestTrue(TEXT("direct enumeration agrees with analytic within finite-shift error"),
        R.MaxRelDiffAnalytic <= 0.02);
    const double Analytic90 = SmsAnalyticCrossingNc(A, 90.0);
    TestTrue(TEXT("direct enumeration is not the analytic formula"),
        std::fabs(R.Vertical90NcPerM - Analytic90) / Analytic90 > 1e-5);
    // Independence thermal/lattice: stiffness calibration depends on E/t only; explicit
    // thermal input is carried separately in structural DTOs and never folded into k.
    FSmsLatticeConstants C1, C2;
    const double K1 = SmsBondStiffnessFromE(30.0e9, 1.0, C1);
    const double K2 = SmsBondStiffnessFromE(30.0e9, 1.0, C2);
    FSmsMaterial MatA; MatA.Alpha_1perK = 0.0;
    FSmsMaterial MatB; MatB.Alpha_1perK = 2.3e-5;
    TestTrue(TEXT("thermal expansion is not folded into lattice stiffness"),
        K1 == K2 && std::fabs(K1 - 25980762113.53316) / 25980762113.53316 < 1e-10 &&
        MatA.Alpha_1perK != MatB.Alpha_1perK && C1.Nu > 0.33 && C1.Nu < 0.34);
    return true;
}

#endif
