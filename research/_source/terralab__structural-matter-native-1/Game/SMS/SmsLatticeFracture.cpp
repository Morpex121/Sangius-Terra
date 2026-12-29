#include "SMS/SmsLattice.h"

#include <algorithm>
#include <cmath>

namespace SmsNative
{
    namespace
    {
        struct FSmsBondStrainState
        {
            std::vector<int> ActiveIndex;
            std::vector<double> Strain;
            std::vector<double> Ext;
        };

        void SmsComputeBondStrains(const FSmsSentGeometry& Geo,
            const std::vector<double>& L0, const std::vector<double>& U,
            const std::vector<char>& Active, FSmsBondStrainState& Out)
        {
            Out.ActiveIndex.clear(); Out.Strain.clear(); Out.Ext.clear();
            for (std::size_t Bi = 0; Bi < Geo.Bonds.size(); ++Bi)
            {
                if (!Active[Bi]) continue;
                const int I = Geo.Bonds[Bi].first, J = Geo.Bonds[Bi].second;
                const FVec2 R = Geo.Nodes[static_cast<std::size_t>(J)] - Geo.Nodes[static_cast<std::size_t>(I)];
                const double L = L0[Bi];
                if (!(L > 0.0)) continue;
                const FVec2 N = R * (1.0 / L);
                const FVec2 Du(U[static_cast<std::size_t>(2 * J)] - U[static_cast<std::size_t>(2 * I)],
                    U[static_cast<std::size_t>(2 * J + 1)] - U[static_cast<std::size_t>(2 * I + 1)]);
                const double Ext = SmsDot(Du, N);
                Out.ActiveIndex.push_back(static_cast<int>(Bi));
                Out.Ext.push_back(Ext);
                Out.Strain.push_back(Ext / L);
            }
        }

        bool SmsLatticeSolveAt(const FSmsSentGeometry& Geo, const std::vector<double>& L0,
            double K, double Delta, const std::vector<char>& Active, double RegDiag,
            std::vector<double>& OutU, FSmsSymMatrix& OutK, double& OutReaction,
            FSmsSolveOutcome& OutOutcome)
        {
            const int N = static_cast<int>(Geo.Nodes.size());
            SmsAssembleAxialStiffness(Geo.Nodes, Geo.Bonds, K, &Active, OutK);
            std::vector<char> Fixed(static_cast<std::size_t>(2 * N), 0);
            std::vector<double> FixedVals(static_cast<std::size_t>(2 * N), 0.0);
            for (int Nn : Geo.Left)
            {
                Fixed[static_cast<std::size_t>(2 * Nn)] = 1;
                FixedVals[static_cast<std::size_t>(2 * Nn)] = -0.5 * Delta;
            }
            for (int Nn : Geo.Right)
            {
                Fixed[static_cast<std::size_t>(2 * Nn)] = 1;
                FixedVals[static_cast<std::size_t>(2 * Nn)] = 0.5 * Delta;
            }
            const int Pin = Geo.Left.empty() ? 0 : Geo.Left[0];
            Fixed[static_cast<std::size_t>(2 * Pin + 1)] = 1;
            FixedVals[static_cast<std::size_t>(2 * Pin + 1)] = 0.0;
            std::vector<double> F(static_cast<std::size_t>(2 * N), 0.0);
            if (!SmsSolveDirichlet(OutK, F, Fixed, FixedVals, RegDiag, 1e-14, OutU, OutOutcome))
            {
                return false;
            }
            std::vector<double> Force;
            OutK.Apply(OutU, Force);
            double Rx = 0.0;
            for (int Nn : Geo.Right) Rx += Force[static_cast<std::size_t>(2 * Nn)];
            OutReaction = std::fabs(Rx);
            (void)L0;
            return true;
        }
    }

    FSmsLatticeFractureResult SmsFractureLattice(double A, double E, double Gc,
        double Thickness, double W, double H, double XNotch, double YTip,
        double NcPerM, int MaxBreaks)
    {
        FSmsLatticeFractureResult Out;
        Out.Dx_m = A; Out.NcPerM = NcPerM;
        if (!(A > 0.0) || !(E > 0.0) || !(Gc > 0.0) || !(Thickness > 0.0) ||
            !(W > 0.0) || !(H > 0.0) || !(NcPerM > 0.0) || MaxBreaks <= 0)
        {
            Out.Status = ESmsStatus::RejectedInvalidInput;
            return Out;
        }
        const FSmsSentGeometry Geo = SmsSentGeometry(A, W, H, XNotch, YTip);
        Out.NNodes = static_cast<int>(Geo.Nodes.size());
        Out.NBondsInitial = static_cast<int>(Geo.Bonds.size());
        if (Geo.Bonds.empty() || Geo.Left.empty() || Geo.Right.empty())
        {
            Out.Status = ESmsStatus::RejectedInvalidInput;
            return Out;
        }
        FSmsLatticeConstants Constants;
        const double K = SmsBondStiffnessFromE(E, Thickness, Constants);
        Out.K_Nm = K;
        std::vector<double> L0All(Geo.Bonds.size(), 0.0);
        double SumL = 0.0;
        for (std::size_t Bi = 0; Bi < Geo.Bonds.size(); ++Bi)
        {
            const FVec2 R = Geo.Nodes[static_cast<std::size_t>(Geo.Bonds[Bi].second)] -
                Geo.Nodes[static_cast<std::size_t>(Geo.Bonds[Bi].first)];
            L0All[Bi] = SmsNorm(R);
            SumL += L0All[Bi];
        }
        const double L0Mean = SumL / static_cast<double>(Geo.Bonds.size());
        Out.L0_m = L0Mean;
        const double EBond = Gc * Thickness / NcPerM;
        const double Sc = std::sqrt(2.0 * EBond / (K * L0Mean * L0Mean));
        Out.BondEnergy_J = EBond; Out.Sc = Sc;
        const double ANom = (H - YTip) * Thickness;
        std::vector<char> Active(Geo.Bonds.size(), 1);
        const double RegDiag = 1e-7 * K;
        std::vector<double> U, UUnit;
        FSmsSymMatrix K0;
        FSmsSolveOutcome Outcome;
        double DummyR = 0.0;
        if (!SmsLatticeSolveAt(Geo, L0All, K, 1.0, Active, RegDiag, UUnit, K0, DummyR, Outcome))
        {
            Out.bOk = false; Out.Status = ESmsStatus::SolverFailed; return Out;
        }
        FSmsBondStrainState UnitState;
        SmsComputeBondStrains(Geo, L0All, UUnit, Active, UnitState);
        double MaxUnit = 0.0;
        for (double S : UnitState.Strain) MaxUnit = std::max(MaxUnit, S);
        if (!(MaxUnit > 0.0) || !std::isfinite(MaxUnit))
        {
            Out.bOk = false; Out.Status = ESmsStatus::ZeroTangent; return Out;
        }
        double Delta = (Sc / MaxUnit) * (1.0 + 1e-9);
        double WExt = 0.0, E_frac = 0.0;
        double RCur = 0.0;
        std::vector<char> ActiveNow = Active;
        if (!SmsLatticeSolveAt(Geo, L0All, K, Delta, ActiveNow, RegDiag, U, K0, RCur, Outcome))
        {
            Out.bOk = false; Out.Status = ESmsStatus::SolverFailed; return Out;
        }
        WExt += 0.5 * RCur * Delta; // linear elastic work from 0 to first threshold
        bool bThrough = false, bLimit = false, bZeroTangent = false;
        int Events = 0;
        int NBroke = 0;
        double ActualLen = 0.0;
        std::vector<int> CrackBonds;
        while (Events < MaxBreaks)
        {
            bool bAnyBreak = false;
            bool bSolveAfterBreak = true;
            while (true)
            {
                FSmsBondStrainState State;
                SmsComputeBondStrains(Geo, L0All, U, ActiveNow, State);
                std::vector<int> OverPos;
                for (std::size_t P = 0; P < State.Strain.size(); ++P)
                {
                    if (State.Strain[P] > Sc * (1.0 - 1e-12)) OverPos.push_back(static_cast<int>(P));
                }
                if (OverPos.empty()) break;
                for (int Pos : OverPos)
                {
                    const int Bi = State.ActiveIndex[static_cast<std::size_t>(Pos)];
                    const double Ext = State.Ext[static_cast<std::size_t>(Pos)];
                    E_frac += 0.5 * K * Ext * Ext;
                    ActiveNow[static_cast<std::size_t>(Bi)] = 0;
                    ++NBroke;
                    ActualLen += L0All[static_cast<std::size_t>(Bi)];
                    CrackBonds.push_back(Bi);
                }
                bAnyBreak = true;
                if (!SmsLatticeSolveAt(Geo, L0All, K, Delta, ActiveNow, RegDiag, U, K0, RCur, Outcome))
                {
                    bLimit = true; bSolveAfterBreak = false; break;
                }
                if (!SmsConnectedGroups(Out.NNodes, Geo.Bonds, ActiveNow, Geo.Left, Geo.Right))
                {
                    bThrough = true;
                    break;
                }
            }
            if (bThrough) { ++Events; break; }
            if (!bSolveAfterBreak) break;
            if (bAnyBreak)
            {
                ++Events;
            }
            FSmsBondStrainState State;
            SmsComputeBondStrains(Geo, L0All, U, ActiveNow, State);
            if (State.ActiveIndex.empty()) { bLimit = true; break; }
            double MaxS = 0.0;
            for (double S : State.Strain) MaxS = std::max(MaxS, S);
            if (MaxS <= 0.0)
            {
                const double NewDelta = Delta * 1.01 + 1e-9;
                std::vector<double> UNew;
                FSmsSymMatrix KNew;
                FSmsSolveOutcome NewOutcome;
                double NewR = 0.0;
                if (!SmsLatticeSolveAt(Geo, L0All, K, NewDelta, ActiveNow, RegDiag, UNew, KNew, NewR, NewOutcome))
                {
                    bLimit = true; break;
                }
                WExt += 0.5 * (RCur + NewR) * (NewDelta - Delta);
                Delta = NewDelta; U.swap(UNew); K0 = KNew; RCur = NewR;
                continue;
            }
            const double DeltaNext = Delta * (Sc / MaxS) * (1.0 + 1e-8);
            if (!std::isfinite(DeltaNext) || DeltaNext > Delta * 10.0)
            {
                // Central-force truss formed a zero/near-zero tangent mechanism.
                bLimit = true; bZeroTangent = true; break;
            }
            std::vector<double> UNext;
            FSmsSymMatrix KNext;
            FSmsSolveOutcome NextOutcome;
            double RNext = 0.0;
            if (!SmsLatticeSolveAt(Geo, L0All, K, DeltaNext, ActiveNow, RegDiag, UNext, KNext, RNext, NextOutcome))
            {
                bLimit = true; break;
            }
            WExt += 0.5 * (RCur + RNext) * (DeltaNext - Delta);
            Delta = DeltaNext; U.swap(UNext); K0 = KNext; RCur = RNext;
        }
        FSmsBondStrainState FinalState;
        SmsComputeBondStrains(Geo, L0All, U, ActiveNow, FinalState);
        double UEl = 0.0, MaxRemaining = 0.0;
        for (double Ext : FinalState.Ext) UEl += 0.5 * K * Ext * Ext;
        for (double S : FinalState.Strain) MaxRemaining = std::max(MaxRemaining, S);
        Out.bOk = true;
        Out.bThroughCrack = bThrough;
        Out.bSolverLimitReached = bLimit;
        Out.bZeroTangentMechanism = bZeroTangent;
        Out.NBondsBroken = NBroke;
        Out.Events = Events;
        Out.FinalDelta_m = Delta;
        Out.E_frac_J = E_frac;
        Out.U_el_J = UEl;
        Out.W_ext_J = WExt;
        Out.LedgerResidual_J = WExt - (UEl + E_frac);
        Out.LedgerResidualRel = std::fabs(Out.LedgerResidual_J) / std::max(std::fabs(WExt), 1e-300);
        Out.G_f_nom_Jm2 = ANom > 0.0 ? E_frac / ANom : 0.0;
        Out.G_f_over_Gc = Out.G_f_nom_Jm2 / Gc;
        Out.ActualBrokenLengthSum_m = ActualLen;
        Out.MaxRemainingStrain = MaxRemaining;
        Out.Status = bThrough ? ESmsStatus::Ok : (bLimit ? ESmsStatus::Blocked : ESmsStatus::NotReached);
        return Out;
    }
}
