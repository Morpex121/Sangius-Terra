#pragma once

#include "SMS/SmsOracles.h"
#include "SMS/SmsSparse.h"
#include "SMS/SmsTypes.h"

#include <utility>
#include <vector>

namespace SmsNative
{
    void SmsTriangularGeometry(double W, double H, double A,
        std::vector<FVec2>& OutNodes, std::vector<std::pair<int, int>>& OutBonds);
    double SmsNodeMass(double Rho, double A, double Thickness);
    void SmsAssembleAxialStiffness(const std::vector<FVec2>& Nodes,
        const std::vector<std::pair<int, int>>& Bonds, double K,
        const std::vector<char>* Active, FSmsSymMatrix& OutMatrix);
    void SmsPerNodeVirialStress(const std::vector<FVec2>& Nodes,
        const std::vector<std::pair<int, int>>& Bonds, const std::vector<double>& U,
        double K, const std::vector<int>& SelectedNodes, double CellArea, double Thickness,
        std::array<double, 3>& OutStress);

    struct FSmsAffinePatchResult
    {
        bool bOk = false;
        int NNodes = 0;
        int NBonds = 0;
        int NFreeNodes = 0;
        double K_Nm = 0.0;
        FSmsLatticeConstants Constants;
        double DispRelError = 0.0;
        double FreeForceResidualRel = 0.0;
        std::array<double, 3> StressVirial = {{0.0, 0.0, 0.0}};
        std::array<double, 3> StressAnalytic = {{0.0, 0.0, 0.0}};
        double StressRelError = 0.0;
        double RigidMotionStressRel = 0.0;
    };
    FSmsAffinePatchResult SmsLatticeAffinePatch(double A = 0.02, int Nx = 12, int Ny = 8,
        double E = 30.0e9, double Nu = 1.0 / 3.0, double Thickness = 1.0);

    struct FSmsBeamRow
    {
        double Spacing_m = 0.0;
        int NNodes = 0;
        int NBonds = 0;
        int NFixed = 0;
        int NLoaded = 0;
        double K_Nm = 0.0;
        double TipDeflection_m = 0.0;
        FSmsLatticeConstants Constants;
        bool bOk = false;
    };
    FSmsBeamRow SmsSolveCantileverMesh(const std::vector<FVec2>& Nodes,
        const std::vector<std::pair<int, int>>& Bonds, double K, double Spacing,
        double P, double L, const FSmsLatticeConstants& Constants);
    std::vector<FSmsBeamRow> SmsLatticeCantilever(const std::vector<double>& Spacings,
        double L = 0.5, double H = 0.05, double P = 1000.0, double E = 30.0e9,
        double Thickness = 1.0);

    struct FSmsSentGeometry
    {
        std::vector<FVec2> Nodes;
        std::vector<std::pair<int, int>> Bonds;
        std::vector<int> Left;
        std::vector<int> Right;
    };
    FSmsSentGeometry SmsSentGeometry(double A, double W = 0.6, double H = 0.3,
        double XNotch = 0.3, double YTip = 0.15);
    bool SmsConnectedGroups(int NNodes, const std::vector<std::pair<int, int>>& Bonds,
        const std::vector<char>& Active, const std::vector<int>& GroupA,
        const std::vector<int>& GroupB);

    struct FSmsLatticeFractureResult
    {
        bool bOk = false;
        bool bThroughCrack = false;
        bool bSolverLimitReached = false;
        bool bZeroTangentMechanism = false;
        int NNodes = 0;
        int NBondsInitial = 0;
        int NBondsBroken = 0;
        int Events = 0;
        double Dx_m = 0.0;
        double K_Nm = 0.0;
        double L0_m = 0.0;
        double NcPerM = 0.0;
        double BondEnergy_J = 0.0;
        double Sc = 0.0;
        double FinalDelta_m = 0.0;
        double E_frac_J = 0.0;
        double U_el_J = 0.0;
        double W_ext_J = 0.0;
        double LedgerResidual_J = 0.0;
        double LedgerResidualRel = 0.0;
        double G_f_nom_Jm2 = 0.0;
        double G_f_over_Gc = 0.0;
        double ActualBrokenLengthSum_m = 0.0;
        double MaxRemainingStrain = 0.0;
        ESmsStatus Status = ESmsStatus::Blocked;
    };
    FSmsLatticeFractureResult SmsFractureLattice(double A, double E, double Gc,
        double Thickness, double W, double H, double XNotch, double YTip,
        double NcPerM, int MaxBreaks = 200);
}
