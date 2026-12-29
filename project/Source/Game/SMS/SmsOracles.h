#pragma once

#include "SMS/SmsTypes.h"

#include <utility>
#include <vector>

namespace SmsNative
{
    // Independent analytic/geometric oracles (no solver-derived quantities).
    FSmsMat3 SmsPlaneStressC(double E, double Nu);

    struct FSmsTimoshenkoResult
    {
        double EulerBernoulli_m = 0.0;
        double Shear_m = 0.0;
        double Timoshenko_m = 0.0;
        double G_Pa = 0.0;
        double I_m4 = 0.0;
        double A_m2 = 0.0;
    };
    FSmsTimoshenkoResult SmsTimoshenkoCantilever(double P, double L, double H, double T,
        double E, double Nu, double Kappa = 5.0 / 6.0);

    std::vector<FVec2> SmsTriangularCellBondVectors(double A);
    std::vector<FVec2> SmsPdCellBonds(double A, double Horizon);
    double SmsTriangularCellArea(double A);

    struct FSmsLatticeConstants
    {
        double C11 = 0.0;
        double C22 = 0.0;
        double C12 = 0.0;
        double C66 = 0.0;
        double E = 0.0;
        double Nu = 0.0;
        double IsotropyResidual = 0.0;
    };
    FSmsLatticeConstants SmsLatticeElasticConstants(const std::vector<FVec2>& BondVectors,
        double CellArea, double K);
    double SmsBondStiffnessFromE(double E, double Thickness, FSmsLatticeConstants& OutConstants);
    double SmsPdStiffnessFromE(double E, double A, double HorizonFactor, double Thickness,
        FSmsLatticeConstants& OutConstants, int& OutBondsPerCell);

    int SmsSegmentCrossings(const std::vector<FVec2>& Nodes,
        const std::vector<std::pair<int, int>>& Bonds, const FVec2& P0, const FVec2& P1);

    void SmsOracleBuildLatticePatch(double A, int Nx, int Ny,
        std::vector<FVec2>& OutNodes, std::vector<std::pair<int, int>>& OutBonds);

    struct FSmsCrossingDir
    {
        double AngleDeg = 0.0;
        double MeanCount = 0.0;
        double MeanNcPerM = 0.0;
        double MinNcPerM = 0.0;
        double MaxNcPerM = 0.0;
        double AnalyticNcPerM = 0.0;
        double RelDiffAnalytic = 0.0;
        int Shifts = 0;
        int BondsInPatch = 0;
        double SegmentLength_m = 0.0;
    };
    struct FSmsCrossingDensityResult
    {
        double Spacing_m = 0.0;
        std::vector<FSmsCrossingDir> Dirs;
        double Vertical90NcPerM = 0.0;
        double OrientationAverageNcPerM = 0.0;
        double AnisotropyRatio = 0.0;
        double MaxRelDiffAnalytic = 0.0;
    };
    FSmsCrossingDensityResult SmsCrossingDensityOracle(double A,
        const std::vector<double>& OrientationsDeg, int Shifts, int LengthCells);
    double SmsAnalyticCrossingNc(double A, double AngleDeg);

    struct FSmsExactDissipation
    {
        double ClosedForm = 0.0;
        double Simpson = 0.0;
        double RelDiff = 0.0;
    };
    FSmsExactDissipation SmsExactOneElementDissipation(double E, double Eps0, double EpsC);

    struct FSmsExactEpscResult
    {
        bool bOk = false;
        double Eps0 = 0.0;
        double EpsC = 0.0;
        double R = 0.0;
        double LegacyEpsC = 0.0;
        double LegacyFactor = 0.0;
        double SourceRefEpsC = 0.0; // RD-1 STRUCTURAL-REFERENCE fem.py formula (source model)
    };
    FSmsExactEpscResult SmsExactEpscCrackBand(double E, double Sigma0, double Gc, double H);
}
