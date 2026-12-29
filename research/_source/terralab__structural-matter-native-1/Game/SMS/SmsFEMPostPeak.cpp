#include "SMS/SmsFEM.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace SmsNative
{
    // TEST-ONLY E3 post-peak continuation candidate.
    // Exact crack-band epsc (RD-2), staggered displacement continuation, Newton-like
    // consistent-tangent singularity probe, adaptive step control and full state rollback.
    // It is not a validated monolithic arc-length solver: if the tangent is singular it
    // stops as BLOCKED and is never selected for runtime.
    FSmsFemPostPeakResult SmsFemPostPeakCandidate(double H, double E, double Nu, double Gc,
        double Sigma0, double Thickness, int MaxAcceptedSteps, double InitialStep, double MinStep)
    {
        FSmsFemPostPeakResult Out;
        Out.Status = ESmsStatus::ExperimentalUnverified;
        if (!(H > 0.0) || !(E > 0.0) || !(Gc > 0.0) || !(Sigma0 > 0.0) || !(Thickness > 0.0) ||
            MaxAcceptedSteps <= 0 || !(InitialStep > 0.0) || !(MinStep > 0.0))
        {
            Out.Status = ESmsStatus::RejectedInvalidInput;
            return Out;
        }
        const double W = 0.6, Ht = 0.3, XTip = 0.3, YTip = 0.15;
        const double MaxDelta = 0.08;
        const double TolD = 2e-4;
        FSmsQ4Mesh Mesh;
        FSmsFemSentInfo Info;
        if (!SmsBuildFemSentMesh(H, E, Nu, Thickness, W, Ht, XTip, YTip, Mesh, Info))
        {
            Out.Status = ESmsStatus::RejectedInvalidInput;
            return Out;
        }
        const int NE = static_cast<int>(Mesh.Elems.size());
        const int NDof = 2 * static_cast<int>(Mesh.Nodes.size());
        const double Eps0 = Sigma0 / E;
        std::vector<double> EpscElem(static_cast<std::size_t>(NE), 0.0);
        for (int Ei = 0; Ei < NE; ++Ei)
        {
            const FSmsExactEpscResult R = SmsExactEpscCrackBand(E, Sigma0, Gc,
                Mesh.Elems[static_cast<std::size_t>(Ei)].H);
            EpscElem[static_cast<std::size_t>(Ei)] = R.bOk ? R.EpsC : 1e-3;
        }
        std::vector<int> FixedDofs;
        for (int N : Info.LeftNodes) FixedDofs.push_back(2 * N);
        for (int N : Info.RightNodes) FixedDofs.push_back(2 * N);
        FixedDofs.push_back(Info.PinDofY);
        std::sort(FixedDofs.begin(), FixedDofs.end());
        FixedDofs.erase(std::unique(FixedDofs.begin(), FixedDofs.end()), FixedDofs.end());
        std::vector<char> Fixed(static_cast<std::size_t>(NDof), 0);
        for (int D : FixedDofs) Fixed[static_cast<std::size_t>(D)] = 1;
        auto BcVals = [&Mesh, &FixedDofs, W](double Delta)
        {
            std::vector<double> Vals(FixedDofs.size(), 0.0);
            for (std::size_t K = 0; K < FixedDofs.size(); ++K)
            {
                const int D = FixedDofs[K];
                const int N = D / 2, C = D % 2;
                if (C == 0)
                {
                    const double X = Mesh.Nodes[static_cast<std::size_t>(N)].X;
                    if (std::fabs(X) < 1e-9) Vals[K] = -0.5 * Delta;
                    else if (std::fabs(X - W) < 1e-9) Vals[K] = 0.5 * Delta;
                }
            }
            return Vals;
        };
        auto SolveAt = [&](const std::vector<std::array<double, 4>>& DIn, double DeltaVal,
            std::vector<double>& OutU) -> bool
        {
            const std::vector<double> Bc = BcVals(DeltaVal);
            std::vector<double> FullVals(static_cast<std::size_t>(NDof), 0.0);
            for (std::size_t K = 0; K < FixedDofs.size(); ++K)
                FullVals[static_cast<std::size_t>(FixedDofs[K])] = Bc[K];
            std::vector<double> ZeroF(static_cast<std::size_t>(NDof), 0.0);
            FSmsSolveOutcome Outcome;
            return Mesh.SolveDirichlet(DIn, Fixed, FullVals, ZeroF, OutU, Outcome);
        };
        std::vector<std::array<double, 4>> D(static_cast<std::size_t>(NE), std::array<double, 4>{{0.0, 0.0, 0.0, 0.0}});
        std::vector<std::array<double, 4>> Kappa(static_cast<std::size_t>(NE), std::array<double, 4>{{0.0, 0.0, 0.0, 0.0}});
        std::vector<double> U(static_cast<std::size_t>(NDof), 0.0);
        std::vector<double> UPrev = U;
        std::vector<double> FintPrev(static_cast<std::size_t>(NDof), 0.0);
        std::vector<std::array<double, 3>> EpsPrev;
        Mesh.GpStrain(U, EpsPrev);
        double Delta = 0.0, EDiss = 0.0, Psi = 0.0, WExt = 0.0;
        double Step = InitialStep;
        bool bBlocked = false;
        for (int Accepted = 0; Accepted < MaxAcceptedSteps; ++Accepted)
        {
            if (Delta > MaxDelta - 1e-15) break;
            const double DeltaTrial = std::min(Delta + Step, MaxDelta);
            std::vector<std::array<double, 4>> DCur = D;
            std::vector<std::array<double, 4>> KappaNew = Kappa;
            std::vector<double> UNew = U;
            std::vector<std::array<double, 3>> EpsNew = EpsPrev;
            bool bConverged = false;
            bool bSolveFail = false;
            double LastResid = 1.0;
            for (int Sweep = 1; Sweep <= 25; ++Sweep)
            {
                ++Out.Newtons;
                if (!SolveAt(DCur, DeltaTrial, UNew)) { bSolveFail = true; break; }
                Mesh.GpStrain(UNew, EpsNew);
                std::vector<std::array<double, 4>> DLaw = D;
                double Resid = 0.0;
                for (int Gp = 0; Gp < NE * 4; ++Gp)
                {
                    const int Ei = Gp / 4, Gi = Gp % 4;
                    const double Pr = Mesh.GpPrincipalMax(EpsNew[static_cast<std::size_t>(Gp)]);
                    const double Kn = std::max(Kappa[static_cast<std::size_t>(Ei)][static_cast<std::size_t>(Gi)], Pr);
                    KappaNew[static_cast<std::size_t>(Ei)][static_cast<std::size_t>(Gi)] = Kn;
                    const double Epsc = EpscElem[static_cast<std::size_t>(Ei)];
                    double Dl = (Kn - Eps0) / std::max(Epsc - Eps0, 1e-30);
                    Dl = std::min(std::max(Dl, 0.0), 0.9999);
                    Dl = std::max(Dl, D[static_cast<std::size_t>(Ei)][static_cast<std::size_t>(Gi)]);
                    DLaw[static_cast<std::size_t>(Ei)][static_cast<std::size_t>(Gi)] = Dl;
                    Resid = std::max(Resid, std::fabs(Dl -
                        DCur[static_cast<std::size_t>(Ei)][static_cast<std::size_t>(Gi)]));
                }
                LastResid = Resid;
                if (Resid < TolD)
                {
                    DCur = DLaw;
                    bConverged = true;
                    break;
                }
                for (int Ei = 0; Ei < NE; ++Ei)
                {
                    for (int Gi = 0; Gi < 4; ++Gi)
                    {
                        DCur[static_cast<std::size_t>(Ei)][static_cast<std::size_t>(Gi)] += 0.5 * (
                            DLaw[static_cast<std::size_t>(Ei)][static_cast<std::size_t>(Gi)] -
                            DCur[static_cast<std::size_t>(Ei)][static_cast<std::size_t>(Gi)]);
                    }
                }
            }
            if (!bConverged)
            {
                ++Out.Rollbacks;
                if (bSolveFail) Out.bZeroTangent = true;
                Step *= 0.5;
                if (Step < MinStep)
                {
                    Out.bRolledBack = true;
                    bBlocked = true;
                    Out.Status = ESmsStatus::Blocked;
                    break;
                }
                continue;
            }
            // Consistent-tangent singularity probe at the trial state.
            FSmsSymMatrix Kt;
            Mesh.AssembleConsistentTangent(DCur, EpsNew, KappaNew, Eps0, EpscElem, Kt);
            std::vector<double> ZeroF(static_cast<std::size_t>(NDof), 0.0);
            std::vector<double> ZeroVals(static_cast<std::size_t>(NDof), 0.0);
            std::vector<double> ProbeU;
            FSmsSolveOutcome ProbeOutcome;
            if (!SmsSolveDirichlet(Kt, ZeroF, Fixed, ZeroVals, 0.0, 1e-12, ProbeU, ProbeOutcome))
            {
                Out.bZeroTangent = true;
                Out.bRolledBack = true;
                ++Out.Rollbacks;
                Step *= 0.5;
                if (Step < MinStep)
                {
                    bBlocked = true;
                    Out.Status = ESmsStatus::Blocked;
                    break;
                }
                continue;
            }
            // Accept the trial state atomically (no partial mutation before this point).
            for (int Ei = 0; Ei < NE; ++Ei)
            {
                for (int Gi = 0; Gi < 4; ++Gi)
                {
                    const double DDv = DCur[static_cast<std::size_t>(Ei)][static_cast<std::size_t>(Gi)] -
                        D[static_cast<std::size_t>(Ei)][static_cast<std::size_t>(Gi)];
                    const auto& EpM = EpsPrev[static_cast<std::size_t>(Ei * 4 + Gi)];
                    const auto& EpN = EpsNew[static_cast<std::size_t>(Ei * 4 + Gi)];
                    const double Mid[3] = {0.5 * (EpM[0] + EpN[0]), 0.5 * (EpM[1] + EpN[1]), 0.5 * (EpM[2] + EpN[2])};
                    double DE[3] = {0.0, 0.0, 0.0};
                    for (int R = 0; R < 3; ++R) for (int C = 0; C < 3; ++C) DE[R] += Mesh.D0.M[R][C] * Mid[C];
                    double SMid = 0.0;
                    for (int R = 0; R < 3; ++R) SMid += Mid[R] * DE[R];
                    EDiss += 0.5 * DDv * SMid * Mesh.Elems[static_cast<std::size_t>(Ei)].Gps[static_cast<std::size_t>(Gi)].Volume;
                }
            }
            Psi = Mesh.StrainEnergy(EpsNew, DCur);
            std::vector<double> FintNew;
            Mesh.InternalForce(UNew, DCur, FintNew);
            for (int Df : FixedDofs)
            {
                const double Du = UNew[static_cast<std::size_t>(Df)] - UPrev[static_cast<std::size_t>(Df)];
                const double FAvg = 0.5 * (FintPrev[static_cast<std::size_t>(Df)] + FintNew[static_cast<std::size_t>(Df)]);
                WExt += FAvg * Du;
            }
            FintPrev = FintNew; UPrev = UNew; U = UNew; D = DCur; Kappa = KappaNew;
            EpsPrev = EpsNew; Delta = DeltaTrial;
            ++Out.AcceptedSteps;
            Step = std::min(Step * 1.15, InitialStep * 4.0);
            (void)LastResid;
        }
        Out.bOk = true;
        Out.FinalDelta_m = Delta;
        Out.E_diss_J = EDiss;
        Out.Psi_el_J = Psi;
        Out.W_ext_J = WExt;
        Out.ResidualRel = std::fabs(WExt - (EDiss + Psi)) / std::max(std::fabs(WExt), 1e-300);
        if (!bBlocked) Out.Status = ESmsStatus::ExperimentalUnverified;
        return Out;
    }
}
