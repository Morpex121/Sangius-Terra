#include "SMS/SmsNodeBeam.h"
#include "SMS/SmsConnectivity.h"
#include "SMS/SmsLattice.h"
#include "SMS/SmsOracles.h"

#include <algorithm>
#include <cmath>
#include <functional>

namespace SmsNative
{
    FSmsImpactResult SmsRunImpact(double A, double VImpact, double DtFactor, int NSteps,
        double BreakStrain, bool bHasYield, double YieldStrain, double Damping,
        double L, double H, double E, double Rho, double Thickness, double StrikerFrac)
    {
        FSmsImpactResult Out;
        Out.A_m = A; Out.DtFactor = DtFactor; Out.VImpact = VImpact;
        Out.BreakStrain = BreakStrain; Out.YieldStrain = bHasYield ? YieldStrain : 0.0;
        Out.Damping = Damping;
        if (!(A > 0.0) || !(L > 0.0) || !(H > 0.0) || !(E > 0.0) || !(Rho > 0.0) ||
            !(Thickness > 0.0) || !(DtFactor > 0.0) || NSteps <= 0)
        {
            return Out;
        }
        std::vector<FVec2> Nodes;
        std::vector<std::pair<int, int>> Bonds;
        SmsTriangularGeometry(L, H, A, Nodes, Bonds);
        FSmsLatticeConstants Constants;
        const double K = SmsBondStiffnessFromE(E, Thickness, Constants);
        const double NodeMass = SmsNodeMass(Rho, A, Thickness);
        FSmsNodeBeamSystem Sys;
        Sys.Init(Nodes, Bonds, K, NodeMass, Damping, true, BreakStrain, bHasYield, YieldStrain);
        Out.NNodes = static_cast<int>(Nodes.size());
        Out.NBondsInitial = static_cast<int>(Bonds.size());
        double XMin = Nodes[0].X, XMax = Nodes[0].X;
        for (const FVec2& P : Nodes) { XMin = std::min(XMin, P.X); XMax = std::max(XMax, P.X); }
        const double XCut = XMin + StrikerFrac * (XMax - XMin);
        std::vector<FVec2> V0(Nodes.size(), FVec2(0.0, 0.0));
        for (std::size_t I = 0; I < Nodes.size(); ++I)
        {
            if (Nodes[I].X <= XCut) V0[I].X = VImpact;
        }
        Sys.SetState(Nodes, V0);
        const FSmsNodeBeamState S0 = Sys.EnergyState();
        const double E0 = S0.K + S0.U_el;
        Out.E0_J = E0;
        Out.MomentumXInitial = S0.MomentumX;
        const double CWave = std::sqrt(E / Rho);
        const double DtCfl = 0.3 * A / CWave;
        const double Dt = DtCfl * DtFactor;
        Out.Dt_s = Dt;
        FSmsForceDiag LastDiag;
        for (int Step = 0; Step < NSteps; ++Step)
        {
            Sys.Step(Dt, LastDiag);
        }
        Out.Steps = NSteps;
        Out.TSim_s = Dt * static_cast<double>(NSteps);
        const FSmsNodeBeamState SF = Sys.EnergyState();
        const double EFinal = SF.K + SF.U_el + SF.E_plast + SF.E_frac + SF.E_damp;
        const double ENum = EFinal - E0;
        Out.K_J = SF.K; Out.U_el_J = SF.U_el; Out.E_plast_J = SF.E_plast;
        Out.E_frac_J = SF.E_frac; Out.E_damp_J = SF.E_damp;
        Out.E_num_residual_J = ENum;
        Out.ClosureRel = std::fabs(ENum) / std::max(E0, 1e-300);
        Out.E_num_over_E0 = ENum / std::max(E0, 1e-300);
        Out.MomentumXFinal = SF.MomentumX;
        Out.MomentumRelError = std::fabs(SF.MomentumX - Out.MomentumXInitial) /
            std::max(std::fabs(Out.MomentumXInitial), 1e-300);
        Out.BondsBroken = Sys.BrokenEvents;
        Out.PlasticEvents = Sys.PlasticEvents;
        Out.MaxStrain = LastDiag.MaxStrain;
        Out.UsedIntegrator = Sys.LastIntegrator;
        std::vector<std::pair<int, int>> ActiveEdges;
        for (std::size_t Bi = 0; Bi < Sys.BondA.size(); ++Bi)
        {
            if (Sys.Active[Bi]) ActiveEdges.push_back(std::make_pair(Sys.BondA[Bi], Sys.BondB[Bi]));
        }
        std::vector<int> Labels;
        int NComp = 0;
        SmsComponentsFull(Out.NNodes, ActiveEdges, Labels, NComp);
        Out.Fragments = NComp;
        std::vector<int> Sizes(static_cast<std::size_t>(NComp), 0);
        for (int Lb : Labels) if (Lb >= 0 && Lb < NComp) Sizes[static_cast<std::size_t>(Lb)]++;
        std::sort(Sizes.begin(), Sizes.end(), std::greater<int>());
        if (Sizes.size() > 20) Sizes.resize(20);
        Out.FragmentSizes = Sizes;
        Out.FinalX = Sys.X; Out.FinalV = Sys.V; Out.FinalMass = Sys.Mass;
        Out.ActiveBonds = ActiveEdges;
        Out.bOk = true;
        return Out;
    }
}
