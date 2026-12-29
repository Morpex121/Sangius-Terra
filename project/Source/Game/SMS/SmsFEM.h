#pragma once

#include "SMS/SmsOracles.h"
#include "SMS/SmsSparse.h"
#include "SMS/SmsTypes.h"

#include <array>
#include <vector>

namespace SmsNative
{
    struct FSmsQ4Gauss
    {
        double B[3][8] = {};
        double DetJ = 0.0;
        double Volume = 0.0;
        double K0[8][8] = {};
    };

    struct FSmsQ4Element
    {
        std::array<int, 4> Nodes = {{0, 0, 0, 0}};
        std::array<int, 8> Dofs = {{0, 0, 0, 0, 0, 0, 0, 0}};
        std::array<FSmsQ4Gauss, 4> Gps;
        double Area = 0.0;
        double H = 0.0;
    };

    class FSmsQ4Mesh
    {
    public:
        std::vector<FVec2> Nodes;
        std::vector<FSmsQ4Element> Elems;
        FSmsMat3 D0;
        double E_Pa = 30.0e9;
        double Nu = 1.0 / 3.0;
        double Thickness = 1.0;

        bool Build(const std::vector<FVec2>& InNodes,
            const std::vector<std::array<int, 4>>& ElemNodes,
            double InE, double InNu, double InT);
        void AssembleStiffness(const std::vector<std::array<double, 4>>& D, FSmsSymMatrix& OutK) const;
        void AssembleConsistentTangent(const std::vector<std::array<double, 4>>& D,
            const std::vector<std::array<double, 3>>& Eps,
            const std::vector<std::array<double, 4>>& KappaHist,
            double Eps0, const std::vector<double>& EpscElem, FSmsSymMatrix& OutK) const;
        void GpStrain(const std::vector<double>& U, std::vector<std::array<double, 3>>& OutEps) const;
        double GpPrincipalMax(const std::array<double, 3>& Eps) const;
        void InternalForce(const std::vector<double>& U,
            const std::vector<std::array<double, 4>>& D, std::vector<double>& OutF) const;
        double StrainEnergy(const std::vector<std::array<double, 3>>& Eps,
            const std::vector<std::array<double, 4>>& D) const;
        bool SolveDirichlet(const std::vector<std::array<double, 4>>& D,
            const std::vector<char>& Fixed, const std::vector<double>& FixedVals,
            const std::vector<double>& F, std::vector<double>& OutU,
            FSmsSolveOutcome& OutOutcome) const;
    };

    bool SmsBuildQ4RectMesh(double W, double H, int Nx, int Ny, double E, double Nu,
        double Thickness, std::vector<FVec2>& OutNodes,
        std::vector<std::array<int, 4>>& OutElems);

    struct FSmsFemAffineResult
    {
        bool bOk = false;
        int NNodes = 0;
        int NElems = 0;
        double DispRelError = 0.0;
        std::array<double, 3> StressGpAvg = {{0.0, 0.0, 0.0}};
        std::array<double, 3> StressAnalytic = {{0.0, 0.0, 0.0}};
        double StressRelError = 0.0;
        double RigidMotionStressRel = 0.0;
    };
    FSmsFemAffineResult SmsFemAffinePatch(double E = 30.0e9, double Nu = 1.0 / 3.0);

    struct FSmsFemBeamRow
    {
        bool bOk = false;
        double Spacing_m = 0.0;
        int NNodes = 0;
        int NElems = 0;
        int Nx = 0, Ny = 0;
        double TipDeflection_m = 0.0;
    };
    std::vector<FSmsFemBeamRow> SmsFemCantilever(const std::vector<double>& Spacings,
        double L = 0.5, double H = 0.05, double P = 1000.0, double E = 30.0e9,
        double Nu = 1.0 / 3.0, double Thickness = 1.0);

    struct FSmsFemSentInfo
    {
        bool bOk = false;
        int Nx = 0;
        int NyElems = 0;
        int IxSlit = 0;
        int IyTip = 0;
        double XTip = 0.0;
        double YTip = 0.0;
        std::vector<int> LeftNodes;
        std::vector<int> RightNodes;
        int PinNode = 0;
        int PinDofY = 0;
    };
    bool SmsBuildFemSentMesh(double H, double E, double Nu, double Thickness,
        double W, double Ht, double XTip, double YTip,
        FSmsQ4Mesh& OutMesh, FSmsFemSentInfo& OutInfo);

    struct FSmsFemFractureResult
    {
        bool bOk = false;
        bool bThroughCrack = false;
        bool bSolverLimitReached = false;
        double HNominal_m = 0.0;
        double ElemHMin_m = 0.0;
        double ElemHMax_m = 0.0;
        double Eps0 = 0.0;
        double EpscMin = 0.0;
        double EpscMax = 0.0;
        double ANominal_m2 = 0.0;
        int NNodes = 0;
        int NElems = 0;
        int Nx = 0;
        int NyElems = 0;
        double YTipActual = 0.0;
        int Steps = 0;
        int Retries = 0;
        int TotalSweeps = 0;
        double MaxLawResidual = 0.0;
        double FinalDelta_m = 0.0;
        double E_diss_J = 0.0;
        double Psi_el_final_J = 0.0;
        double W_ext_J = 0.0;
        double LedgerResidual_J = 0.0;
        double LedgerResidualRel = 0.0;
        double G_f_nom_Jm2 = 0.0;
        double G_f_over_Gc = 0.0;
        double PeakReaction_N = 0.0;
        double DamagedElemFraction = 0.0;
        double DamagedArea_m2 = 0.0;
        double DFinalMax = 0.0;
        ESmsStatus Status = ESmsStatus::Blocked;
    };

    // Source model from STRUCTURAL-REFERENCE-RD-1 fem.py (V1 crack-band law, no post-hoc
    // normalization). E3 FAIL is expected and preserved.
    FSmsFemFractureResult SmsFemFracture(double H, double E = 30.0e9, double Nu = 1.0 / 3.0,
        double Gc = 300.0e3, double Sigma0 = 30.0e6, double Thickness = 1.0,
        double W = 0.6, double Ht = 0.3, double XTip = 0.3, double YTip = 0.15,
        int MaxSteps = 3000, double MaxDelta = 0.08, double TolD = 2e-4,
        double MaxDDPerStep = 0.05, int MaxSweeps = 25);

    // Test-only post-peak solver candidate (step control + rollback + tangent singularity
    // detection). Never runtime; returns Blocked/ExperimentalUnverified, never PASS.
    struct FSmsFemPostPeakResult
    {
        bool bOk = false;
        bool bZeroTangent = false;
        bool bRolledBack = false;
        int AcceptedSteps = 0;
        int Rollbacks = 0;
        int Newtons = 0;
        double FinalDelta_m = 0.0;
        double E_diss_J = 0.0;
        double Psi_el_J = 0.0;
        double W_ext_J = 0.0;
        double ResidualRel = 0.0;
        ESmsStatus Status = ESmsStatus::ExperimentalUnverified;
    };
    FSmsFemPostPeakResult SmsFemPostPeakCandidate(double H, double E, double Nu, double Gc,
        double Sigma0, double Thickness, int MaxAcceptedSteps = 200, double InitialStep = 1e-5,
        double MinStep = 1e-9);
}
