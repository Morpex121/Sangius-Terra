#include "SMS/SmsCriteria.h"
#include "SMS/SmsFEM.h"
#include "SMS/SmsLattice.h"
#include "SMS/SmsPeridynamics.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSmsNativeE1AffineTest, "Game.SMS.Native.E1AffinePatch",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSmsNativeE1AffineTest::RunTest(const FString&)
{
    using namespace SmsNative;
    const FSmsAffinePatchResult Lat = SmsLatticeAffinePatch();
    TestTrue(TEXT("lattice affine ran"), Lat.bOk);
    AddInfo(FString::Printf(TEXT("SMS_E1 lattice nodes=%d bonds=%d u_err=%.6g s_err=%.6g r_err=%.6g"),
        Lat.NNodes, Lat.NBonds, Lat.DispRelError, Lat.StressRelError, Lat.RigidMotionStressRel));
    TestTrue(TEXT("lattice affine criteria"), SmsCriteriaAffine(Lat.DispRelError, Lat.StressRelError, Lat.RigidMotionStressRel));
    TestTrue(TEXT("lattice effective constants"), Lat.Constants.E > 2.99e10 && Lat.Constants.E < 3.01e10 &&
        Lat.Constants.Nu > 0.33 && Lat.Constants.Nu < 0.34);

    const FSmsPdAffineResult Pd = SmsPdAffinePatch();
    TestTrue(TEXT("PD affine ran"), Pd.bOk);
    AddInfo(FString::Printf(TEXT("SMS_E1 PD nodes=%d bonds=%d per_cell=%d u_err=%.6g s_err=%.6g r_err=%.6g"),
        Pd.NNodes, Pd.NBonds, Pd.NBondsPerCell, Pd.DispRelError, Pd.StressRelError, Pd.RigidMotionStressRel));
    TestTrue(TEXT("PD affine criteria"), SmsCriteriaAffine(Pd.DispRelError, Pd.StressRelError, Pd.RigidMotionStressRel));

    const FSmsFemAffineResult Fem = SmsFemAffinePatch();
    TestTrue(TEXT("FEM affine ran"), Fem.bOk);
    AddInfo(FString::Printf(TEXT("SMS_E1 FEM nodes=%d elems=%d u_err=%.6g s_err=%.6g r_err=%.6g"),
        Fem.NNodes, Fem.NElems, Fem.DispRelError, Fem.StressRelError, Fem.RigidMotionStressRel));
    TestTrue(TEXT("FEM affine criteria"), SmsCriteriaAffine(Fem.DispRelError, Fem.StressRelError, Fem.RigidMotionStressRel));

    // Common solver-selection boundary: no universality claim and no runtime fracture.
    TestFalse(TEXT("voxel not continuum"), SmsSelectModel(ESmsModelKind::VoxelConnectivity, true, false, false).bAccepted);
    TestFalse(TEXT("lattice cannot arbitrary nu"), SmsSelectModel(ESmsModelKind::QuasiStaticLattice, false, true, false).bAccepted);
    TestFalse(TEXT("fracture candidate blocked runtime"), SmsSelectModel(ESmsModelKind::FemCrackBand, true, false, true).bAccepted);
    TestTrue(TEXT("FEM elastic selectable"), SmsSelectModel(ESmsModelKind::FemCrackBand, true, false, false).bAccepted);
    const FSmsModelCapability Vox = SmsGetModelCapability(ESmsModelKind::VoxelConnectivity);
    TestFalse(TEXT("voxel continuum elastic false"), Vox.bContinuumElastic);
    TestFalse(TEXT("no runtime activation"), Vox.bRuntimeAllowed);

    FSmsStructuralProblem Bad;
    std::string Why;
    TestFalse(TEXT("empty problem rejected"), SmsValidateProblem(Bad, Why));
    Bad.Material.E_Pa = std::numeric_limits<double>::quiet_NaN();
    Bad.Nodes.push_back(FSmsNode());
    TestFalse(TEXT("nonfinite material rejected"), SmsValidateProblem(Bad, Why));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSmsNativeE2CantileverTest, "Game.SMS.Native.E2Cantilever",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSmsNativeE2CantileverTest::RunTest(const FString&)
{
    using namespace SmsNative;
    const double L = 0.5, H = 0.05, P = 1000.0, E = 30.0e9, Nu = 1.0 / 3.0, T = 1.0;
    const FSmsTimoshenkoResult Oracle = SmsTimoshenkoCantilever(P, L, H, T, E, Nu);
    AddInfo(FString::Printf(TEXT("SMS_E2 oracle EB=%.12g shear=%.12g Timoshenko=%.12g"),
        Oracle.EulerBernoulli_m, Oracle.Shear_m, Oracle.Timoshenko_m));
    TestTrue(TEXT("Timoshenko > EB"), Oracle.Timoshenko_m > Oracle.EulerBernoulli_m);

    const std::vector<double> NbSp = {0.0125, 0.003125, 0.0015625};
    const std::vector<FSmsBeamRow> NbRows = SmsLatticeCantilever(NbSp, L, H, P, E, T);
    TestTrue(TEXT("NB/LAT rows"), NbRows.size() == 3);
    double NbFinest = 0.0, NbCoarsest = 0.0;
    if (NbRows.size() == 3)
    {
        NbCoarsest = std::fabs(std::fabs(NbRows[0].TipDeflection_m) - Oracle.Timoshenko_m) / Oracle.Timoshenko_m;
        NbFinest = std::fabs(std::fabs(NbRows[2].TipDeflection_m) - Oracle.Timoshenko_m) / Oracle.Timoshenko_m;
        AddInfo(FString::Printf(TEXT("SMS_E2 NB coarsest=%.6g finest=%.6g nodes=%d/%d"),
            NbCoarsest, NbFinest, NbRows[0].NNodes, NbRows[2].NNodes));
        TestTrue(TEXT("NB/LAT finest <=5% and < coarsest"), SmsCriteriaE2(NbFinest, NbCoarsest, 0.05));
    }

    const std::vector<double> FemSp = {0.0125, 0.00625, 0.003125};
    const std::vector<FSmsFemBeamRow> FemRows = SmsFemCantilever(FemSp, L, H, P, E, Nu, T);
    TestTrue(TEXT("FEM rows"), FemRows.size() == 3);
    if (FemRows.size() == 3)
    {
        const double C = std::fabs(std::fabs(FemRows[0].TipDeflection_m) - Oracle.Timoshenko_m) / Oracle.Timoshenko_m;
        const double F = std::fabs(std::fabs(FemRows[2].TipDeflection_m) - Oracle.Timoshenko_m) / Oracle.Timoshenko_m;
        AddInfo(FString::Printf(TEXT("SMS_E2 FEM coarsest=%.6g finest=%.6g elems=%d/%d"),
            C, F, FemRows[0].NElems, FemRows[2].NElems));
        TestTrue(TEXT("FEM finest <=5% and < coarsest"), SmsCriteriaE2(F, C, 0.05));
    }

    const std::vector<double> PdSp = {0.0125, 0.00625, 0.003125};
    const std::vector<FSmsBeamRow> PdRows = SmsPdCantilever(PdSp, L, H, P, E, 3.0, T);
    TestTrue(TEXT("PD rows"), PdRows.size() == 3);
    if (PdRows.size() == 3)
    {
        const double C = std::fabs(std::fabs(PdRows[0].TipDeflection_m) - Oracle.Timoshenko_m) / Oracle.Timoshenko_m;
        const double F = std::fabs(std::fabs(PdRows[2].TipDeflection_m) - Oracle.Timoshenko_m) / Oracle.Timoshenko_m;
        AddInfo(FString::Printf(TEXT("SMS_E2 PD coarsest=%.6g finest=%.6g nodes=%d/%d"),
            C, F, PdRows[0].NNodes, PdRows[2].NNodes));
        TestTrue(TEXT("PD finest <=15% and < coarsest"), SmsCriteriaE2(F, C, 0.15));
    }
    return true;
}

#endif
