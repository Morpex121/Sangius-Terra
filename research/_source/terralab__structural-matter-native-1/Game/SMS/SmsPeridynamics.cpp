#include "SMS/SmsPeridynamics.h"

#include <algorithm>
#include <cmath>

namespace SmsNative
{
    void SmsPdHorizonBonds(const std::vector<FVec2>& Nodes, double A, double HorizonFactor,
        std::vector<std::pair<int, int>>& OutBonds)
    {
        OutBonds.clear();
        const double Horizon = HorizonFactor * A * (1.0 + 1e-9);
        const double R2 = Horizon * Horizon * (1.0 + 1e-12);
        const int N = static_cast<int>(Nodes.size());
        for (int I = 0; I < N; ++I)
        {
            const FVec2& Pi = Nodes[static_cast<std::size_t>(I)];
            for (int J = I + 1; J < N; ++J)
            {
                const FVec2 D = Nodes[static_cast<std::size_t>(J)] - Pi;
                const double D2 = D.X * D.X + D.Y * D.Y;
                if (D2 > 1e-24 && D2 <= R2) OutBonds.push_back(std::make_pair(I, J));
            }
        }
    }

    FSmsPdMesh SmsBuildPdStrip(double Lx, double Ly, double Dx, double Delta, double Thickness)
    {
        FSmsPdMesh M;
        M.Dx = Dx; M.Delta = Delta; M.CellArea = SmsSqrt3 / 2.0 * Dx * Dx;
        const double Dy = Dx * SmsSqrt3 / 2.0;
        const int Ny = static_cast<int>(std::floor(Ly / Dy + 1e-9)) + 1;
        for (int J = 0; J < Ny; ++J)
        {
            const double Y = J * Dy;
            const double Off = (J % 2) ? 0.5 * Dx : 0.0;
            for (int I = 0;; ++I)
            {
                const double X = I * Dx + Off;
                if (X > Lx + 1e-9) break;
                M.Nodes.push_back(FVec2(X, Y));
            }
        }
        const int N = static_cast<int>(M.Nodes.size());
        const double R2 = (Delta * (1.0 + 1e-9)) * (Delta * (1.0 + 1e-9));
        for (int I = 0; I < N; ++I)
        {
            const FVec2& Pi = M.Nodes[static_cast<std::size_t>(I)];
            for (int J = I + 1; J < N; ++J)
            {
                const FVec2 D = M.Nodes[static_cast<std::size_t>(J)] - Pi;
                const double D2 = D.X * D.X + D.Y * D.Y;
                if (D2 <= R2)
                {
                    M.Bi.push_back(I); M.Bj.push_back(J);
                }
            }
        }
        M.Volume.assign(static_cast<std::size_t>(N), M.CellArea * Thickness);
        return M;
    }

    FSmsPdAffineResult SmsPdAffinePatch(double A, int Nx, int Ny,
        double E, double HorizonFactor, double Thickness)
    {
        FSmsPdAffineResult R;
        const double W = (Nx - 1) * A;
        const double H = (Ny - 1) * (SmsSqrt3 / 2.0) * A;
        std::vector<FVec2> Nodes;
        std::vector<std::pair<int, int>> Nearest;
        SmsTriangularGeometry(W, H, A, Nodes, Nearest);
        std::vector<std::pair<int, int>> Bonds;
        SmsPdHorizonBonds(Nodes, A, HorizonFactor, Bonds);
        R.NNodes = static_cast<int>(Nodes.size());
        R.NBonds = static_cast<int>(Bonds.size());
        R.K_Nm = SmsPdStiffnessFromE(E, A, HorizonFactor, Thickness, R.Constants, R.NBondsPerCell);
        const double Delta = HorizonFactor * A;
        const double Margin = Delta + 0.05 * A;
        double MinX = Nodes[0].X, MaxX = Nodes[0].X, MinY = Nodes[0].Y, MaxY = Nodes[0].Y;
        for (const FVec2& P : Nodes)
        {
            MinX = std::min(MinX, P.X); MaxX = std::max(MaxX, P.X);
            MinY = std::min(MinY, P.Y); MaxY = std::max(MaxY, P.Y);
        }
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
            const bool bBnd = (P.X <= MinX + Margin) || (P.X >= MaxX - Margin) ||
                (P.Y <= MinY + Margin) || (P.Y >= MaxY - Margin);
            if (bBnd)
            {
                Fixed[static_cast<std::size_t>(2 * I)] = 1;
                Fixed[static_cast<std::size_t>(2 * I + 1)] = 1;
                FixedVals[static_cast<std::size_t>(2 * I)] = UAff[static_cast<std::size_t>(2 * I)];
                FixedVals[static_cast<std::size_t>(2 * I + 1)] = UAff[static_cast<std::size_t>(2 * I + 1)];
            }
            else FreeNodes.push_back(I);
        }
        R.NFreeNodes = static_cast<int>(FreeNodes.size());
        if (FreeNodes.empty()) return R;
        FSmsSymMatrix K;
        SmsAssembleAxialStiffness(Nodes, Bonds, R.K_Nm, nullptr, K);
        std::vector<double> F(static_cast<std::size_t>(2 * Nodes.size()), 0.0);
        std::vector<double> Sol;
        FSmsSolveOutcome Outcome;
        if (!SmsSolveDirichlet(K, F, Fixed, FixedVals, 0.0, 1e-14, Sol, Outcome)) return R;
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
        std::vector<double> KU;
        K.Apply(UAff, KU);
        std::vector<double> ResFree;
        for (int N : FreeNodes)
        {
            ResFree.push_back(KU[static_cast<std::size_t>(2 * N)]);
            ResFree.push_back(KU[static_cast<std::size_t>(2 * N + 1)]);
        }
        R.FreeForceResidualRel = NormVec(ResFree) / std::max(NormVec(KU), 1e-300);
        const double CellArea = SmsTriangularCellArea(A);
        SmsPerNodeVirialStress(Nodes, Bonds, UAff, R.K_Nm, FreeNodes, CellArea, Thickness, R.StressVirial);
        const FSmsMat3 C = SmsPlaneStressC(E, 1.0 / 3.0);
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
        SmsPerNodeVirialStress(Nodes, Bonds, URigid, R.K_Nm, FreeNodes, CellArea, Thickness, SigRigid);
        R.RigidMotionStressRel = std::sqrt(SigRigid[0] * SigRigid[0] + SigRigid[1] * SigRigid[1] +
            SigRigid[2] * SigRigid[2]) / std::max(std::sqrt(SA), 1e-300);
        R.bOk = true;
        return R;
    }

    std::vector<FSmsBeamRow> SmsPdCantilever(const std::vector<double>& Spacings,
        double L, double H, double P, double E, double HorizonFactor, double Thickness)
    {
        std::vector<FSmsBeamRow> Rows;
        for (double A : Spacings)
        {
            std::vector<FVec2> Nodes;
            std::vector<std::pair<int, int>> Nearest;
            SmsTriangularGeometry(L, H, A, Nodes, Nearest);
            std::vector<std::pair<int, int>> Bonds;
            SmsPdHorizonBonds(Nodes, A, HorizonFactor, Bonds);
            FSmsLatticeConstants Constants;
            int NPerCell = 0;
            const double K = SmsPdStiffnessFromE(E, A, HorizonFactor, Thickness, Constants, NPerCell);
            Rows.push_back(SmsSolveCantileverMesh(Nodes, Bonds, K, A, P, L, Constants));
        }
        return Rows;
    }
}
