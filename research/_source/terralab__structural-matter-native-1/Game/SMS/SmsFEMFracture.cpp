#include "SMS/SmsFEM.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <vector>

namespace SmsNative
{
    namespace
    {
        double SmsFemEpscSource(double E, double Eps0, double Gc, double H)
        {
            const double R = Gc / (E * Eps0 * Eps0 * H);
            const double Rr = (-1.0 + std::sqrt(9.0 + 24.0 * R)) / 2.0;
            return Rr * Eps0;
        }

        bool SmsFemThroughCrack(const FSmsQ4Mesh& Mesh, const std::vector<std::array<double, 4>>& D,
            const FSmsFemSentInfo& Info, double Threshold)
        {
            const int Nx = Info.Nx, Nye = Info.NyElems;
            std::vector<char> Damaged(static_cast<std::size_t>(Nx * Nye), 0);
            for (int E = 0; E < Nx * Nye; ++E)
            {
                double Mean = 0.0;
                for (int G = 0; G < 4; ++G) Mean += D[static_cast<std::size_t>(E)][static_cast<std::size_t>(G)];
                Mean *= 0.25;
                Damaged[static_cast<std::size_t>(E)] = Mean > Threshold ? 1 : 0;
            }
            std::vector<int> Starts;
            for (int Ey : {Info.IyTip - 1, Info.IyTip})
            {
                for (int Ex : {Info.IxSlit - 1, Info.IxSlit})
                {
                    if (Ey < 0 || Ey >= Nye || Ex < 0 || Ex >= Nx) continue;
                    const int Idx = Ey * Nx + Ex;
                    if (Damaged[static_cast<std::size_t>(Idx)]) Starts.push_back(Idx);
                }
            }
            if (Starts.empty()) return false;
            std::vector<char> Seen(static_cast<std::size_t>(Nx * Nye), 0);
            std::vector<int> Stack;
            for (int S : Starts) { if (!Seen[static_cast<std::size_t>(S)]) { Seen[static_cast<std::size_t>(S)] = 1; Stack.push_back(S); } }
            const int DX[4] = {1, -1, 0, 0};
            const int DY[4] = {0, 0, 1, -1};
            while (!Stack.empty())
            {
                const int Idx = Stack.back(); Stack.pop_back();
                const int Ey = Idx / Nx, Ex = Idx % Nx;
                if (Ey == 0) return true;
                for (int Dd = 0; Dd < 4; ++Dd)
                {
                    const int Ex2 = Ex + DX[Dd], Ey2 = Ey + DY[Dd];
                    if (Ex2 < 0 || Ex2 >= Nx || Ey2 < 0 || Ey2 >= Nye) continue;
                    const int J = Ey2 * Nx + Ex2;
                    if (Damaged[static_cast<std::size_t>(J)] && !Seen[static_cast<std::size_t>(J)])
                    {
                        Seen[static_cast<std::size_t>(J)] = 1;
                        Stack.push_back(J);
                    }
                }
            }
            return false;
        }
    }

    bool SmsBuildFemSentMesh(double H, double E, double Nu, double Thickness,
        double W, double Ht, double XTip, double YTip,
        FSmsQ4Mesh& OutMesh, FSmsFemSentInfo& OutInfo)
    {
        OutInfo = FSmsFemSentInfo();
        const int Nx = static_cast<int>(std::llround(W / H));
        std::vector<double> Ys;
        const double HyRatio = Ht / H;
        const double YtRatio = YTip / H;
        if (std::fabs(HyRatio - std::round(HyRatio)) < 1e-9 &&
            std::fabs(YtRatio - std::round(YtRatio)) < 1e-9)
        {
            const int Ny = static_cast<int>(std::llround(HyRatio));
            for (int I = 0; I <= Ny; ++I) Ys.push_back(Ht * I / static_cast<double>(Ny));
        }
        else
        {
            std::vector<double> Raw;
            for (double Y = 0.0; Y < YTip - 1e-12; Y += H) Raw.push_back(Y);
            Raw.push_back(YTip);
            for (double Y = YTip + H; Y < Ht - 1e-12; Y += H) Raw.push_back(Y);
            Raw.push_back(Ht);
            std::vector<double> Rounded;
            for (double Y : Raw) Rounded.push_back(std::round(Y * 1e12) / 1e12);
            std::sort(Rounded.begin(), Rounded.end());
            Rounded.erase(std::unique(Rounded.begin(), Rounded.end()), Rounded.end());
            Ys = Rounded;
        }
        if (Ys.size() < 2 || std::fabs(Ys.back() - Ht) > 1e-9 || std::fabs(Ys.front()) > 1e-12) return false;
        const int NyRows = static_cast<int>(Ys.size());
        const int NyElems = NyRows - 1;
        std::vector<double> Xs;
        for (int I = 0; I <= Nx; ++I) Xs.push_back(W * I / static_cast<double>(Nx));
        int IxSlit = 0;
        for (int I = 1; I <= Nx; ++I) if (std::fabs(Xs[I] - XTip) < std::fabs(Xs[IxSlit] - XTip)) IxSlit = I;
        int IyTip = 0;
        for (int I = 1; I < NyRows; ++I) if (std::fabs(Ys[I] - YTip) < std::fabs(Ys[IyTip] - YTip)) IyTip = I;
        if (std::fabs(Xs[IxSlit] - XTip) > 1e-9 || std::fabs(Ys[IyTip] - YTip) > 1e-9) return false;
        std::vector<FVec2> Nodes;
        for (int Iy = 0; Iy < NyRows; ++Iy)
        {
            for (int Ix = 0; Ix <= Nx; ++Ix) Nodes.push_back(FVec2(Xs[Ix], Ys[Iy]));
        }
        const int BaseN = static_cast<int>(Nodes.size());
        auto BaseId = [Nx](int Ix, int Iy) { return Iy * (Nx + 1) + Ix; };
        std::map<std::pair<int, int>, int> Dup;
        for (int Iy = IyTip + 1; Iy < NyRows; ++Iy)
        {
            Dup[std::make_pair(IxSlit, Iy)] = static_cast<int>(Nodes.size());
            Nodes.push_back(FVec2(Xs[IxSlit], Ys[Iy]));
        }
        auto NodeFor = [&Dup, Nx, IxSlit, IyTip](int Ix, int Iy, bool bRight)
        {
            if (Ix == IxSlit && Iy > IyTip && bRight)
            {
                const auto It = Dup.find(std::make_pair(Ix, Iy));
                if (It != Dup.end()) return It->second;
            }
            return Iy * (Nx + 1) + Ix;
        };
        std::vector<std::array<int, 4>> Elems;
        Elems.reserve(static_cast<std::size_t>(Nx * NyElems));
        for (int Ey = 0; Ey < NyElems; ++Ey)
        {
            for (int Ex = 0; Ex < Nx; ++Ex)
            {
                const bool bRight = Ex >= IxSlit;
                const int N0 = NodeFor(Ex, Ey, bRight);
                const int N1 = NodeFor(Ex + 1, Ey, bRight);
                const int N2 = NodeFor(Ex + 1, Ey + 1, bRight);
                const int N3 = NodeFor(Ex, Ey + 1, bRight);
                Elems.push_back(std::array<int, 4>{{N0, N1, N2, N3}});
            }
        }
        if (!OutMesh.Build(Nodes, Elems, E, Nu, Thickness)) return false;
        OutInfo.bOk = true;
        OutInfo.Nx = Nx; OutInfo.NyElems = NyElems;
        OutInfo.IxSlit = IxSlit; OutInfo.IyTip = IyTip;
        OutInfo.XTip = Xs[IxSlit]; OutInfo.YTip = Ys[IyTip];
        for (int I = 0; I < static_cast<int>(Nodes.size()); ++I)
        {
            if (std::fabs(Nodes[static_cast<std::size_t>(I)].X) < 1e-9) OutInfo.LeftNodes.push_back(I);
            if (std::fabs(Nodes[static_cast<std::size_t>(I)].X - W) < 1e-9) OutInfo.RightNodes.push_back(I);
        }
        int Pin = 0;
        double Best = 1e300;
        for (int I = 0; I < static_cast<int>(Nodes.size()); ++I)
        {
            const FVec2& P = Nodes[static_cast<std::size_t>(I)];
            const double D2 = P.X * P.X + P.Y * P.Y;
            if (D2 < Best) { Best = D2; Pin = I; }
        }
        OutInfo.PinNode = Pin;
        OutInfo.PinDofY = 2 * Pin + 1;
        (void)BaseN;
        return true;
    }

    FSmsFemFractureResult SmsFemFracture(double H, double E, double Nu,
        double Gc, double Sigma0, double Thickness,
        double W, double Ht, double XTip, double YTip,
        int MaxSteps, double MaxDelta, double TolD, double MaxDDPerStep, int MaxSweeps)
    {
        FSmsFemFractureResult Out;
        Out.HNominal_m = H;
        if (!(H > 0.0) || !(E > 0.0) || !(Gc > 0.0) || !(Sigma0 > 0.0) ||
            !(Thickness > 0.0) || MaxSteps <= 0 || MaxSweeps <= 0)
        {
            Out.Status = ESmsStatus::RejectedInvalidInput;
            return Out;
        }
        FSmsQ4Mesh Mesh;
        FSmsFemSentInfo Info;
        if (!SmsBuildFemSentMesh(H, E, Nu, Thickness, W, Ht, XTip, YTip, Mesh, Info))
        {
            Out.Status = ESmsStatus::RejectedInvalidInput;
            return Out;
        }
        const int NE = static_cast<int>(Mesh.Elems.size());
        const int NN = static_cast<int>(Mesh.Nodes.size());
        const int NDof = 2 * NN;
        const double Eps0 = Sigma0 / E;
        const double ANom = (Ht - YTip) * Thickness;
        std::vector<double> EpscElem(static_cast<std::size_t>(NE), 0.0);
        double HMin = 1e300, HMax = 0.0;
        for (int EIdx = 0; EIdx < NE; ++EIdx)
        {
            const double Eh = Mesh.Elems[static_cast<std::size_t>(EIdx)].H;
            HMin = std::min(HMin, Eh); HMax = std::max(HMax, Eh);
            EpscElem[static_cast<std::size_t>(EIdx)] = SmsFemEpscSource(E, Eps0, Gc, Eh);
        }
        std::vector<int> FixedDofs;
        for (int N : Info.LeftNodes) FixedDofs.push_back(2 * N);
        for (int N : Info.RightNodes) FixedDofs.push_back(2 * N);
        FixedDofs.push_back(Info.PinDofY);
        std::sort(FixedDofs.begin(), FixedDofs.end());
        FixedDofs.erase(std::unique(FixedDofs.begin(), FixedDofs.end()), FixedDofs.end());
        std::vector<char> Fixed(static_cast<std::size_t>(NDof), 0);
        for (int Df : FixedDofs) Fixed[static_cast<std::size_t>(Df)] = 1;
        auto BcVals = [&Mesh, &FixedDofs, W](double Delta)
        {
            std::vector<double> Vals(FixedDofs.size(), 0.0);
            for (std::size_t K = 0; K < FixedDofs.size(); ++K)
            {
                const int Dof = FixedDofs[K];
                const int Node = Dof / 2;
                const int Comp = Dof % 2;
                if (Comp == 0)
                {
                    const double X = Mesh.Nodes[static_cast<std::size_t>(Node)].X;
                    if (std::fabs(X) < 1e-9) Vals[K] = -0.5 * Delta;
                    else if (std::fabs(X - W) < 1e-9) Vals[K] = 0.5 * Delta;
                }
            }
            return Vals;
        };
        std::vector<double> ZeroF(static_cast<std::size_t>(NDof), 0.0);
        std::vector<std::array<double, 4>> D(static_cast<std::size_t>(NE), std::array<double, 4>{{0.0, 0.0, 0.0, 0.0}});
        std::vector<std::array<double, 4>> Kappa(static_cast<std::size_t>(NE), std::array<double, 4>{{0.0, 0.0, 0.0, 0.0}});
        std::vector<double> U(static_cast<std::size_t>(NDof), 0.0);
        std::vector<double> UPrev = U;
        std::vector<double> FintPrev(static_cast<std::size_t>(NDof), 0.0);
        std::vector<std::array<double, 3>> EpsPrev;
        Mesh.GpStrain(U, EpsPrev);
        double Delta = 0.0, EDiss = 0.0, WExt = 0.0, Psi = 0.0;
        bool bThrough = false, bLimit = false;
        int Steps = 0, Retries = 0, TotalSweeps = 0;
        double MaxResid = 0.0, PeakReaction = 0.0;
        // Resolve helper: Dirichlet solve with full fixed value vector (zero elsewhere).
        auto SolveAt = [&](const std::vector<std::array<double, 4>>& DIn, double DeltaVal,
            std::vector<double>& OutU) -> bool
        {
            const std::vector<double> Bc = BcVals(DeltaVal);
            std::vector<double> FixedVals(static_cast<std::size_t>(NDof), 0.0);
            for (std::size_t K = 0; K < FixedDofs.size(); ++K) FixedVals[static_cast<std::size_t>(FixedDofs[K])] = Bc[K];
            FSmsSolveOutcome Outcome;
            return Mesh.SolveDirichlet(DIn, Fixed, FixedVals, ZeroF, OutU, Outcome);
        };
        std::vector<double> UUnit;
        if (!SolveAt(D, 1.0, UUnit)) { Out.Status = ESmsStatus::SolverFailed; return Out; }
        std::vector<std::array<double, 3>> EpsUnit;
        Mesh.GpStrain(UUnit, EpsUnit);
        double MaxPrUnit = 0.0;
        for (const auto& Ep : EpsUnit) MaxPrUnit = std::max(MaxPrUnit, Mesh.GpPrincipalMax(Ep));
        const double DeltaOnset = MaxPrUnit > 0.0 ? (0.8 * Eps0 / MaxPrUnit) : 1e-3;
        double Step = std::max(0.2 * DeltaOnset, 1e-6);
        while (Steps < MaxSteps && Delta < MaxDelta - 1e-15)
        {
            const double DeltaTrial = std::min(Delta + Step, MaxDelta);
            std::vector<std::array<double, 4>> DCur = D;
            bool bConverged = false;
            std::vector<double> UNew = U;
            std::vector<std::array<double, 3>> EpsNew = EpsPrev;
            std::vector<std::array<double, 4>> KappaNew = Kappa;
            std::vector<std::array<double, 4>> DLaw = D;
            double LastResid = 1.0;
            bool bSolveFail = false;
            for (int Sweep = 1; Sweep <= MaxSweeps; ++Sweep)
            {
                ++TotalSweeps;
                if (!SolveAt(DCur, DeltaTrial, UNew)) { bSolveFail = true; break; }
                Mesh.GpStrain(UNew, EpsNew);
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
                }
                double Resid = 0.0;
                for (int Ei = 0; Ei < NE; ++Ei)
                {
                    for (int Gi = 0; Gi < 4; ++Gi)
                    {
                        Resid = std::max(Resid, std::fabs(
                            DLaw[static_cast<std::size_t>(Ei)][static_cast<std::size_t>(Gi)] -
                            DCur[static_cast<std::size_t>(Ei)][static_cast<std::size_t>(Gi)]));
                    }
                }
                LastResid = Resid;
                if (LastResid < TolD) { DCur = DLaw; bConverged = true; break; }
                for (int Ei = 0; Ei < NE; ++Ei)
                {
                    for (int Gi = 0; Gi < 4; ++Gi)
                    {
                        DCur[static_cast<std::size_t>(Ei)][static_cast<std::size_t>(Gi)] +=
                            0.5 * (DLaw[static_cast<std::size_t>(Ei)][static_cast<std::size_t>(Gi)] -
                                DCur[static_cast<std::size_t>(Ei)][static_cast<std::size_t>(Gi)]);
                    }
                }
            }
            if (bSolveFail)
            {
                bLimit = true; break;
            }
            if (!bConverged)
            {
                ++Retries; Step *= 0.5;
                if (Step < 1e-9) { bLimit = true; break; }
                continue;
            }
            double MaxDD = 0.0;
            for (int Ei = 0; Ei < NE; ++Ei)
            {
                for (int Gi = 0; Gi < 4; ++Gi)
                {
                    MaxDD = std::max(MaxDD, DLaw[static_cast<std::size_t>(Ei)][static_cast<std::size_t>(Gi)] -
                        D[static_cast<std::size_t>(Ei)][static_cast<std::size_t>(Gi)]);
                }
            }
            if (MaxDD > MaxDDPerStep && Step > 1e-9)
            {
                ++Retries; Step *= 0.5; continue;
            }
            ++Steps;
            Delta = DeltaTrial;
            MaxResid = std::max(MaxResid, LastResid);
            for (int Ei = 0; Ei < NE; ++Ei)
            {
                for (int Gi = 0; Gi < 4; ++Gi)
                {
                    const double DDv = DLaw[static_cast<std::size_t>(Ei)][static_cast<std::size_t>(Gi)] -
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
            Psi = Mesh.StrainEnergy(EpsNew, DLaw);
            std::vector<double> FintNew;
            Mesh.InternalForce(UNew, DLaw, FintNew);
            for (int Df : FixedDofs)
            {
                const double DuFixed = UNew[static_cast<std::size_t>(Df)] - UPrev[static_cast<std::size_t>(Df)];
                const double FAvg = 0.5 * (FintPrev[static_cast<std::size_t>(Df)] + FintNew[static_cast<std::size_t>(Df)]);
                WExt += FAvg * DuFixed;
            }
            FintPrev = FintNew;
            UPrev = UNew;
            D = DLaw;
            Kappa = KappaNew;
            U = UNew;
            EpsPrev = EpsNew;
            double Reaction = 0.0;
            for (int N : Info.RightNodes) Reaction += FintNew[static_cast<std::size_t>(2 * N)];
            PeakReaction = std::max(PeakReaction, std::fabs(Reaction));
            if (SmsFemThroughCrack(Mesh, D, Info, 0.9)) bThrough = true;
            if (bThrough) break;
            if (MaxDD < 0.01) Step = std::min(Step * 1.25, MaxDelta * 0.02);
            else if (MaxDD > 0.04) Step *= 0.8;
            if (Delta + Step > MaxDelta) Step = MaxDelta - Delta;
        }
        double DMax = 0.0, DamageFrac = 0.0, DamageArea = 0.0;
        for (int Ei = 0; Ei < NE; ++Ei)
        {
            double Mean = 0.0;
            for (int Gi = 0; Gi < 4; ++Gi)
            {
                DMax = std::max(DMax, D[static_cast<std::size_t>(Ei)][static_cast<std::size_t>(Gi)]);
                Mean += D[static_cast<std::size_t>(Ei)][static_cast<std::size_t>(Gi)];
            }
            Mean *= 0.25;
            if (Mean > 0.9) DamageFrac += 1.0;
            if (Mean > 0.5) DamageArea += Mesh.Elems[static_cast<std::size_t>(Ei)].Area;
        }
        DamageFrac /= static_cast<double>(NE);
        const double GFNom = EDiss / ANom;
        Out.bOk = true;
        Out.bThroughCrack = bThrough;
        Out.bSolverLimitReached = bLimit;
        Out.ElemHMin_m = HMin; Out.ElemHMax_m = HMax;
        Out.Eps0 = Eps0;
        Out.EpscMin = *std::min_element(EpscElem.begin(), EpscElem.end());
        Out.EpscMax = *std::max_element(EpscElem.begin(), EpscElem.end());
        Out.ANominal_m2 = ANom;
        Out.NNodes = NN; Out.NElems = NE;
        Out.Nx = Info.Nx; Out.NyElems = Info.NyElems; Out.YTipActual = Info.YTip;
        Out.Steps = Steps; Out.Retries = Retries; Out.TotalSweeps = TotalSweeps;
        Out.MaxLawResidual = MaxResid;
        Out.FinalDelta_m = Delta;
        Out.E_diss_J = EDiss; Out.Psi_el_final_J = Psi; Out.W_ext_J = WExt;
        Out.LedgerResidual_J = WExt - (EDiss + Psi);
        Out.LedgerResidualRel = std::fabs(Out.LedgerResidual_J) / std::max(std::fabs(WExt), 1e-300);
        Out.G_f_nom_Jm2 = GFNom; Out.G_f_over_Gc = GFNom / Gc;
        Out.PeakReaction_N = PeakReaction;
        Out.DamagedElemFraction = DamageFrac;
        Out.DamagedArea_m2 = DamageArea;
        Out.DFinalMax = DMax;
        Out.Status = bThrough ? ESmsStatus::Ok : (bLimit ? ESmsStatus::Blocked : ESmsStatus::NotReached);
        return Out;
    }
}
