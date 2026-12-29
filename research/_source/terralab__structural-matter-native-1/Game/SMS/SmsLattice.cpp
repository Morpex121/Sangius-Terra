#include "SMS/SmsLattice.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <utility>

namespace SmsNative
{
    void SmsTriangularGeometry(double W, double H, double A,
        std::vector<FVec2>& OutNodes, std::vector<std::pair<int, int>>& OutBonds)
    {
        OutNodes.clear(); OutBonds.clear();
        const double Dy = SmsSqrt3 * A / 2.0;
        const int Ny = static_cast<int>(std::floor(H / Dy + 1e-9)) + 1;
        for (int J = 0; J < Ny; ++J)
        {
            const double Y = J * Dy;
            const double Off = (J % 2) ? 0.5 * A : 0.0;
            for (int I = 0;; ++I)
            {
                const double X = I * A + Off;
                if (X > W + 1e-9) break;
                OutNodes.push_back(FVec2(X, Y));
            }
        }
        const double Cell = A * 1.1;
        std::map<std::pair<int, int>, std::vector<int>> Grid;
        const double MinLen = 0.95 * A, MaxLen = 1.05 * A;
        for (int I = 0; I < static_cast<int>(OutNodes.size()); ++I)
        {
            const FVec2& P = OutNodes[static_cast<std::size_t>(I)];
            const int Cx = static_cast<int>(std::floor(P.X / Cell));
            const int Cy = static_cast<int>(std::floor(P.Y / Cell));
            for (int Dx = -1; Dx <= 1; ++Dx)
            {
                for (int DyIdx = -1; DyIdx <= 1; ++DyIdx)
                {
                    const auto It = Grid.find(std::make_pair(Cx + Dx, Cy + DyIdx));
                    if (It == Grid.end()) continue;
                    for (int J : It->second)
                    {
                        const double D = SmsNorm(P - OutNodes[static_cast<std::size_t>(J)]);
                        if (D > MinLen && D < MaxLen)
                        {
                            OutBonds.push_back(std::make_pair(J, I));
                        }
                    }
                }
            }
            Grid[std::make_pair(Cx, Cy)].push_back(I);
        }
        std::sort(OutBonds.begin(), OutBonds.end());
        OutBonds.erase(std::unique(OutBonds.begin(), OutBonds.end()), OutBonds.end());
    }

    double SmsNodeMass(double Rho, double A, double Thickness)
    {
        return Rho * (SmsSqrt3 / 2.0) * A * A * Thickness;
    }

    void SmsAssembleAxialStiffness(const std::vector<FVec2>& Nodes,
        const std::vector<std::pair<int, int>>& Bonds, double K,
        const std::vector<char>* Active, FSmsSymMatrix& OutMatrix)
    {
        const int N = static_cast<int>(Nodes.size());
        OutMatrix.Reset(2 * N);
        for (std::size_t Bi = 0; Bi < Bonds.size(); ++Bi)
        {
            if (Active != nullptr && !(*Active)[Bi]) continue;
            const int I = Bonds[Bi].first, J = Bonds[Bi].second;
            const FVec2 D = Nodes[static_cast<std::size_t>(J)] - Nodes[static_cast<std::size_t>(I)];
            const double L = SmsNorm(D);
            if (!(L > 0.0)) continue;
            const double Nx = D.X / L, Ny = D.Y / L;
            const double K00 = K * Nx * Nx, K01 = K * Nx * Ny, K11 = K * Ny * Ny;
            double Ke[4][4];
            Ke[0][0] = K00; Ke[0][1] = K01; Ke[0][2] = -K00; Ke[0][3] = -K01;
            Ke[1][0] = K01; Ke[1][1] = K11; Ke[1][2] = -K01; Ke[1][3] = -K11;
            Ke[2][0] = -K00; Ke[2][1] = -K01; Ke[2][2] = K00; Ke[2][3] = K01;
            Ke[3][0] = -K01; Ke[3][1] = -K11; Ke[3][2] = K01; Ke[3][3] = K11;
            const int G[4] = {2 * I, 2 * I + 1, 2 * J, 2 * J + 1};
            for (int AIdx = 0; AIdx < 4; ++AIdx)
            {
                for (int BIdx = AIdx; BIdx < 4; ++BIdx)
                {
                    if (G[AIdx] <= G[BIdx])
                    {
                        OutMatrix.Add(G[AIdx], G[BIdx], Ke[AIdx][BIdx]);
                    }
                }
            }
        }
    }

    void SmsPerNodeVirialStress(const std::vector<FVec2>& Nodes,
        const std::vector<std::pair<int, int>>& Bonds, const std::vector<double>& U,
        double K, const std::vector<int>& SelectedNodes, double CellArea, double Thickness,
        std::array<double, 3>& OutStress)
    {
        double Sig[3] = {0.0, 0.0, 0.0};
        int Cnt = 0;
        for (int Node : SelectedNodes)
        {
            const int Nb = static_cast<int>(Nodes.size());
            for (std::size_t Bi = 0; Bi < Bonds.size(); ++Bi)
            {
                const int I = Bonds[Bi].first, J = Bonds[Bi].second;
                if (I != Node && J != Node) continue;
                const FVec2 R = Nodes[static_cast<std::size_t>(J)] - Nodes[static_cast<std::size_t>(I)];
                const double L = SmsNorm(R);
                if (!(L > 0.0)) continue;
                const FVec2 N = R * (1.0 / L);
                const FVec2 Du(U[static_cast<std::size_t>(2 * J)] - U[static_cast<std::size_t>(2 * I)],
                    U[static_cast<std::size_t>(2 * J + 1)] - U[static_cast<std::size_t>(2 * I + 1)]);
                const double Ext = SmsDot(Du, N);
                const FVec2 Fv = N * (K * Ext);
                Sig[0] += Fv.X * R.X;
                Sig[1] += Fv.Y * R.Y;
                Sig[2] += 0.5 * (Fv.X * R.Y + Fv.Y * R.X);
            }
            ++Cnt;
            (void)Nb;
        }
        if (Cnt == 0)
        {
            OutStress = {{std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::quiet_NaN(),
                std::numeric_limits<double>::quiet_NaN()}};
            return;
        }
        const double Denom = 2.0 * CellArea * Thickness * static_cast<double>(Cnt);
        OutStress = {{Sig[0] / Denom, Sig[1] / Denom, Sig[2] / Denom}};
    }

    FSmsAffinePatchResult SmsLatticeAffinePatch(double A, int Nx, int Ny,
        double E, double Nu, double Thickness)
    {
        FSmsAffinePatchResult R;
        const double W = (Nx - 1) * A;
        const double H = (Ny - 1) * (SmsSqrt3 / 2.0) * A;
        std::vector<FVec2> Nodes;
        std::vector<std::pair<int, int>> Bonds;
        SmsTriangularGeometry(W, H, A, Nodes, Bonds);
        R.NNodes = static_cast<int>(Nodes.size());
        R.NBonds = static_cast<int>(Bonds.size());
        R.K_Nm = SmsBondStiffnessFromE(E, Thickness, R.Constants);
        const double Margin = 1.01 * A;
        double MaxX = 0.0, MaxY = 0.0;
        for (const FVec2& P : Nodes) { MaxX = std::max(MaxX, P.X); MaxY = std::max(MaxY, P.Y); }
        std::vector<char> Fixed(static_cast<std::size_t>(2 * Nodes.size()), 0);
        std::vector<double> FixedVals(static_cast<std::size_t>(2 * Nodes.size()), 0.0);
        std::vector<int> FreeNodes;
        const double Eps[2][2] = {{1.0e-3, 0.4e-3}, {0.4e-3, 0.5e-3}};
        std::vector<double> UAff(static_cast<std::size_t>(2 * Nodes.size()), 0.0);
        for (int I = 0; I < static_cast<int>(Nodes.size()); ++I)
        {
            const FVec2& P = Nodes[static_cast<std::size_t>(I)];
            UAff[static_cast<std::size_t>(2 * I)] = Eps[0][0] * P.X + Eps[0][1] * P.Y;
            UAff[static_cast<std::size_t>(2 * I + 1)] = Eps[1][0] * P.X + Eps[1][1] * P.Y;
            const bool bBnd = (P.X <= Margin) || (P.X >= MaxX - Margin) ||
                (P.Y <= Margin) || (P.Y >= MaxY - Margin);
            if (bBnd)
            {
                Fixed[static_cast<std::size_t>(2 * I)] = 1;
                Fixed[static_cast<std::size_t>(2 * I + 1)] = 1;
                FixedVals[static_cast<std::size_t>(2 * I)] = UAff[static_cast<std::size_t>(2 * I)];
                FixedVals[static_cast<std::size_t>(2 * I + 1)] = UAff[static_cast<std::size_t>(2 * I + 1)];
            }
            else
            {
                FreeNodes.push_back(I);
            }
        }
        R.NFreeNodes = static_cast<int>(FreeNodes.size());
        FSmsSymMatrix K;
        SmsAssembleAxialStiffness(Nodes, Bonds, R.K_Nm, nullptr, K);
        std::vector<double> F(static_cast<std::size_t>(2 * Nodes.size()), 0.0);
        std::vector<double> Sol;
        FSmsSolveOutcome Outcome;
        if (!SmsSolveDirichlet(K, F, Fixed, FixedVals, 0.0, 1e-14, Sol, Outcome))
        {
            R.bOk = false;
            return R;
        }
        auto NormVec = [](const std::vector<double>& V)
        {
            double S = 0.0;
            for (double X : V) S += X * X;
            return std::sqrt(S);
        };
        double DiffSq = 0.0;
        for (std::size_t I = 0; I < Sol.size(); ++I)
        {
            const double D = Sol[I] - UAff[I];
            DiffSq += D * D;
        }
        R.DispRelError = std::sqrt(DiffSq) / std::max(NormVec(UAff), 1e-300);
        std::vector<double> KUAff;
        K.Apply(UAff, KUAff);
        std::vector<double> ResFree;
        for (int N : FreeNodes)
        {
            ResFree.push_back(KUAff[static_cast<std::size_t>(2 * N)]);
            ResFree.push_back(KUAff[static_cast<std::size_t>(2 * N + 1)]);
        }
        const double ResNorm = NormVec(ResFree);
        const double Denom = std::max(NormVec(KUAff), 1e-300);
        R.FreeForceResidualRel = R.NFreeNodes > 0 ? ResNorm / Denom : 0.0;
        const double CellArea = SmsTriangularCellArea(A);
        std::vector<int> Selected = FreeNodes.empty() ? std::vector<int>() : FreeNodes;
        if (Selected.empty())
        {
            for (int I = 0; I < static_cast<int>(Nodes.size()); ++I) Selected.push_back(I);
        }
        SmsPerNodeVirialStress(Nodes, Bonds, UAff, R.K_Nm, Selected, CellArea, Thickness, R.StressVirial);
        const FSmsMat3 C = SmsPlaneStressC(E, Nu);
        const std::array<double, 3> Voigt = {{Eps[0][0], Eps[1][1], 2.0 * Eps[0][1]}};
        SmsMat3Vec(C, Voigt, R.StressAnalytic);
        double SA = 0.0, SD = 0.0;
        for (int I = 0; I < 3; ++I)
        {
            SA += R.StressAnalytic[I] * R.StressAnalytic[I];
            const double D = R.StressVirial[I] - R.StressAnalytic[I];
            SD += D * D;
        }
        R.StressRelError = std::sqrt(SD) / std::max(std::sqrt(SA), 1e-300);
        const double Theta = 0.1;
        std::vector<double> URigid(static_cast<std::size_t>(2 * Nodes.size()), 0.0);
        for (int I = 0; I < static_cast<int>(Nodes.size()); ++I)
        {
            const FVec2& P = Nodes[static_cast<std::size_t>(I)];
            URigid[static_cast<std::size_t>(2 * I)] = 3.0 - Theta * P.Y;
            URigid[static_cast<std::size_t>(2 * I + 1)] = -2.0 + Theta * P.X;
        }
        std::array<double, 3> SigRigid;
        SmsPerNodeVirialStress(Nodes, Bonds, URigid, R.K_Nm, Selected, CellArea, Thickness, SigRigid);
        R.RigidMotionStressRel = std::sqrt(SigRigid[0] * SigRigid[0] + SigRigid[1] * SigRigid[1] +
            SigRigid[2] * SigRigid[2]) / std::max(std::sqrt(SA), 1e-300);
        R.bOk = true;
        return R;
    }

    FSmsBeamRow SmsSolveCantileverMesh(const std::vector<FVec2>& Nodes,
        const std::vector<std::pair<int, int>>& Bonds, double K, double Spacing,
        double P, double L, const FSmsLatticeConstants& Constants)
    {
        FSmsBeamRow R;
        R.Spacing_m = Spacing; R.K_Nm = K; R.Constants = Constants;
        R.NNodes = static_cast<int>(Nodes.size());
        R.NBonds = static_cast<int>(Bonds.size());
        double MaxX = 0.0;
        for (const FVec2& Pv : Nodes) MaxX = std::max(MaxX, Pv.X);
        std::vector<int> FixedNodes, LoadNodes;
        for (int I = 0; I < static_cast<int>(Nodes.size()); ++I)
        {
            if (Nodes[static_cast<std::size_t>(I)].X <= 0.6 * Spacing) FixedNodes.push_back(I);
            if (Nodes[static_cast<std::size_t>(I)].X >= MaxX - 0.6 * Spacing) LoadNodes.push_back(I);
        }
        R.NFixed = static_cast<int>(FixedNodes.size());
        R.NLoaded = static_cast<int>(LoadNodes.size());
        if (LoadNodes.empty() || FixedNodes.empty()) return R;
        FSmsSymMatrix Km;
        SmsAssembleAxialStiffness(Nodes, Bonds, K, nullptr, Km);
        const int NDof = 2 * static_cast<int>(Nodes.size());
        std::vector<char> Fixed(static_cast<std::size_t>(NDof), 0);
        std::vector<double> FixedVals(static_cast<std::size_t>(NDof), 0.0);
        for (int N : FixedNodes)
        {
            Fixed[static_cast<std::size_t>(2 * N)] = 1;
            Fixed[static_cast<std::size_t>(2 * N + 1)] = 1;
        }
        std::vector<double> F(static_cast<std::size_t>(NDof), 0.0);
        const double Fy = -P / static_cast<double>(LoadNodes.size());
        for (int N : LoadNodes) F[static_cast<std::size_t>(2 * N + 1)] = Fy;
        std::vector<double> U;
        FSmsSolveOutcome Outcome;
        if (!SmsSolveDirichlet(Km, F, Fixed, FixedVals, 0.0, 1e-14, U, Outcome)) return R;
        double SumUy = 0.0;
        for (int N : LoadNodes) SumUy += U[static_cast<std::size_t>(2 * N + 1)];
        R.TipDeflection_m = SumUy / static_cast<double>(LoadNodes.size());
        R.bOk = true;
        (void)L;
        return R;
    }

    std::vector<FSmsBeamRow> SmsLatticeCantilever(const std::vector<double>& Spacings,
        double L, double H, double P, double E, double Thickness)
    {
        std::vector<FSmsBeamRow> Rows;
        FSmsLatticeConstants Constants;
        const double K = SmsBondStiffnessFromE(E, Thickness, Constants);
        for (double A : Spacings)
        {
            std::vector<FVec2> Nodes;
            std::vector<std::pair<int, int>> Bonds;
            SmsTriangularGeometry(L, H, A, Nodes, Bonds);
            Rows.push_back(SmsSolveCantileverMesh(Nodes, Bonds, K, A, P, L, Constants));
        }
        return Rows;
    }

    FSmsSentGeometry SmsSentGeometry(double A, double W, double H, double XNotch, double YTip)
    {
        FSmsSentGeometry Out;
        std::vector<FVec2> BaseNodes;
        std::vector<std::pair<int, int>> BaseBonds;
        SmsTriangularGeometry(W, H, A, BaseNodes, BaseBonds);
        Out.Nodes = BaseNodes;
        const int NBase = static_cast<int>(BaseNodes.size());
        const double Tol = 1e-7 * A;
        std::vector<char> IsSlit(static_cast<std::size_t>(NBase), 0);
        std::vector<int> DupId(static_cast<std::size_t>(NBase), -1);
        for (int I = 0; I < NBase; ++I)
        {
            if (std::fabs(BaseNodes[static_cast<std::size_t>(I)].X - XNotch) <= Tol &&
                BaseNodes[static_cast<std::size_t>(I)].Y > YTip + Tol)
            {
                IsSlit[static_cast<std::size_t>(I)] = 1;
                DupId[static_cast<std::size_t>(I)] = static_cast<int>(Out.Nodes.size());
                Out.Nodes.push_back(BaseNodes[static_cast<std::size_t>(I)]);
            }
        }
        auto SideOf = [XNotch, Tol](double X)
        {
            if (X < XNotch - Tol) return -1;
            if (X > XNotch + Tol) return 1;
            return 0;
        };
        std::vector<std::pair<int, int>> NewBonds;
        for (const std::pair<int, int>& B : BaseBonds)
        {
            int NI = B.first, NJ = B.second;
            const double Xi = BaseNodes[static_cast<std::size_t>(B.first)].X;
            const double Xj = BaseNodes[static_cast<std::size_t>(B.second)].X;
            const int Si = SideOf(Xi), Sj = SideOf(Xj);
            if (IsSlit[static_cast<std::size_t>(B.first)] && Sj != 0)
            {
                if (Sj > 0)
                {
                    NJ = !IsSlit[static_cast<std::size_t>(B.second)] ? B.second : DupId[static_cast<std::size_t>(B.second)];
                    NI = DupId[static_cast<std::size_t>(B.first)];
                }
                else
                {
                    NI = B.first; NJ = B.second;
                }
            }
            else if (IsSlit[static_cast<std::size_t>(B.second)] && Si != 0)
            {
                if (Si > 0)
                {
                    NI = B.first; NJ = DupId[static_cast<std::size_t>(B.second)];
                }
                else
                {
                    NI = B.first; NJ = B.second;
                }
            }
            const FVec2 Pi = Out.Nodes[static_cast<std::size_t>(NI)];
            const FVec2 Pj = Out.Nodes[static_cast<std::size_t>(NJ)];
            const int StateI = SideOf(Pi.X), StateJ = SideOf(Pj.X);
            if (StateI == 0 && StateJ == 0)
            {
                NewBonds.push_back(std::make_pair(NI, NJ));
                continue;
            }
            if (StateI * StateJ < 0)
            {
                const double Span = Pj.X - Pi.X;
                double YInt = 0.5 * (Pi.Y + Pj.Y);
                if (std::fabs(Span) > 1e-15) YInt = Pi.Y + (XNotch - Pi.X) / Span * (Pj.Y - Pi.Y);
                if (YInt > YTip + Tol) continue;
                NewBonds.push_back(std::make_pair(NI, NJ));
            }
            else
            {
                NewBonds.push_back(std::make_pair(NI, NJ));
            }
        }
        std::vector<std::pair<int, int>> Canon;
        for (std::pair<int, int> B : NewBonds)
        {
            if (B.first == B.second) continue;
            if (B.first > B.second) std::swap(B.first, B.second);
            Canon.push_back(B);
        }
        std::sort(Canon.begin(), Canon.end());
        Canon.erase(std::unique(Canon.begin(), Canon.end()), Canon.end());
        Out.Bonds = Canon;
        double MinX = Out.Nodes[0].X, MaxX = Out.Nodes[0].X;
        for (const FVec2& P : Out.Nodes) { MinX = std::min(MinX, P.X); MaxX = std::max(MaxX, P.X); }
        for (int I = 0; I < static_cast<int>(Out.Nodes.size()); ++I)
        {
            if (Out.Nodes[static_cast<std::size_t>(I)].X <= MinX + 0.6 * A) Out.Left.push_back(I);
            if (Out.Nodes[static_cast<std::size_t>(I)].X >= MaxX - 0.6 * A) Out.Right.push_back(I);
        }
        return Out;
    }

    bool SmsConnectedGroups(int NNodes, const std::vector<std::pair<int, int>>& Bonds,
        const std::vector<char>& Active, const std::vector<int>& GroupA,
        const std::vector<int>& GroupB)
    {
        std::vector<std::vector<int>> Adj(static_cast<std::size_t>(NNodes));
        for (std::size_t Bi = 0; Bi < Bonds.size(); ++Bi)
        {
            if (!Active[Bi]) continue;
            Adj[static_cast<std::size_t>(Bonds[Bi].first)].push_back(Bonds[Bi].second);
            Adj[static_cast<std::size_t>(Bonds[Bi].second)].push_back(Bonds[Bi].first);
        }
        std::vector<char> Target(static_cast<std::size_t>(NNodes), 0);
        for (int T : GroupB) Target[static_cast<std::size_t>(T)] = 1;
        std::vector<char> Seen(static_cast<std::size_t>(NNodes), 0);
        std::vector<int> Stack;
        for (int S : GroupA) { if (!Seen[static_cast<std::size_t>(S)]) { Seen[static_cast<std::size_t>(S)] = 1; Stack.push_back(S); } }
        while (!Stack.empty())
        {
            const int U = Stack.back(); Stack.pop_back();
            if (Target[static_cast<std::size_t>(U)]) return true;
            for (int V : Adj[static_cast<std::size_t>(U)])
            {
                if (!Seen[static_cast<std::size_t>(V)])
                {
                    Seen[static_cast<std::size_t>(V)] = 1;
                    Stack.push_back(V);
                }
            }
        }
        return false;
    }
}
