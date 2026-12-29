#include "SMS/SmsThermal.h"
#include "SMS/SmsSparse.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace SmsNative
{
    namespace
    {
        struct FSmsVec3 { double X = 0.0, Y = 0.0, Z = 0.0; };

        bool SmsTetInv(const FSmsVec3 P[4], double InvT[3][3], double& OutVol)
        {
            const double M[3][3] = {
                {P[1].X - P[0].X, P[2].X - P[0].X, P[3].X - P[0].X},
                {P[1].Y - P[0].Y, P[2].Y - P[0].Y, P[3].Y - P[0].Y},
                {P[1].Z - P[0].Z, P[2].Z - P[0].Z, P[3].Z - P[0].Z}
            };
            const double Det = M[0][0] * (M[1][1] * M[2][2] - M[1][2] * M[2][1]) -
                M[0][1] * (M[1][0] * M[2][2] - M[1][2] * M[2][0]) +
                M[0][2] * (M[1][0] * M[2][1] - M[1][1] * M[2][0]);
            if (std::fabs(Det) < 1e-30) return false;
            OutVol = std::fabs(Det) / 6.0;
            const double InvDet = 1.0 / Det;
            InvT[0][0] = (M[1][1] * M[2][2] - M[1][2] * M[2][1]) * InvDet;
            InvT[0][1] = (M[0][2] * M[2][1] - M[0][1] * M[2][2]) * InvDet;
            InvT[0][2] = (M[0][1] * M[1][2] - M[0][2] * M[1][1]) * InvDet;
            InvT[1][0] = (M[1][2] * M[2][0] - M[1][0] * M[2][2]) * InvDet;
            InvT[1][1] = (M[0][0] * M[2][2] - M[0][2] * M[2][0]) * InvDet;
            InvT[1][2] = (M[0][2] * M[1][0] - M[0][0] * M[1][2]) * InvDet;
            InvT[2][0] = (M[1][0] * M[2][1] - M[1][1] * M[2][0]) * InvDet;
            InvT[2][1] = (M[0][1] * M[2][0] - M[0][0] * M[2][1]) * InvDet;
            InvT[2][2] = (M[0][0] * M[1][1] - M[0][1] * M[1][0]) * InvDet;
            return true;
        }

        void SmsTetB(const FSmsVec3 P[4], double B[6][12], double& OutVol)
        {
            for (int R = 0; R < 6; ++R) for (int C = 0; C < 12; ++C) B[R][C] = 0.0;
            double InvT[3][3];
            OutVol = 0.0;
            if (!SmsTetInv(P, InvT, OutVol)) return;
            const double Ref[4][3] = {
                {-1.0, -1.0, -1.0}, {1.0, 0.0, 0.0}, {0.0, 1.0, 0.0}, {0.0, 0.0, 1.0}
            };
            for (int A = 0; A < 4; ++A)
            {
                double DX = 0.0, DY = 0.0, DZ = 0.0;
                for (int C = 0; C < 3; ++C)
                {
                    DX += Ref[A][C] * InvT[C][0];
                    DY += Ref[A][C] * InvT[C][1];
                    DZ += Ref[A][C] * InvT[C][2];
                }
                const int Col = 3 * A;
                B[0][Col] = DX; B[1][Col + 1] = DY; B[2][Col + 2] = DZ;
                B[3][Col] = DY; B[3][Col + 1] = DX;
                B[4][Col + 1] = DZ; B[4][Col + 2] = DY;
                B[5][Col] = DZ; B[5][Col + 2] = DX;
            }
        }

        struct FSmsTetMesh
        {
            std::vector<FSmsVec3> Nodes;
            std::vector<std::array<int, 4>> Tets;
        };

        void SmsBuildBoxMesh(double Lx, double Ly, double Lz, int Nx, int Ny, int Nz, FSmsTetMesh& Out)
        {
            Out.Nodes.clear(); Out.Tets.clear();
            auto Nid = [Ny, Nz](int I, int J, int K) { return (I * (Ny + 1) + J) * (Nz + 1) + K; };
            for (int I = 0; I <= Nx; ++I)
            {
                for (int J = 0; J <= Ny; ++J)
                {
                    for (int K = 0; K <= Nz; ++K)
                    {
                        FSmsVec3 P;
                        P.X = Lx * I / static_cast<double>(Nx);
                        P.Y = Ly * J / static_cast<double>(Ny);
                        P.Z = Lz * K / static_cast<double>(Nz);
                        Out.Nodes.push_back(P);
                    }
                }
            }
            const int Local[8][3] = {{0,0,0},{1,0,0},{0,1,0},{1,1,0},{0,0,1},{1,0,1},{0,1,1},{1,1,1}};
            const int Kuhn[6][4] = {{0,1,3,7},{0,1,5,7},{0,2,3,7},{0,2,6,7},{0,4,5,7},{0,4,6,7}};
            for (int I = 0; I < Nx; ++I)
            {
                for (int J = 0; J < Ny; ++J)
                {
                    for (int K = 0; K < Nz; ++K)
                    {
                        int Ids[8];
                        for (int L = 0; L < 8; ++L)
                        {
                            Ids[L] = Nid(I + Local[L][0], J + Local[L][1], K + Local[L][2]);
                        }
                        for (int T = 0; T < 6; ++T)
                        {
                            std::array<int, 4> Tet = {{Ids[Kuhn[T][0]], Ids[Kuhn[T][1]], Ids[Kuhn[T][2]], Ids[Kuhn[T][3]]}};
                            FSmsVec3 P[4];
                            for (int A = 0; A < 4; ++A) P[A] = Out.Nodes[static_cast<std::size_t>(Tet[A])];
                            const double D1 = P[1].X - P[0].X, D2 = P[1].Y - P[0].Y, D3 = P[1].Z - P[0].Z;
                            const double E1 = P[2].X - P[0].X, E2 = P[2].Y - P[0].Y, E3 = P[2].Z - P[0].Z;
                            const double F1 = P[3].X - P[0].X, F2 = P[3].Y - P[0].Y, F3 = P[3].Z - P[0].Z;
                            const double Cx = D2 * E3 - D3 * E2, Cy = D3 * E1 - D1 * E3, Cz = D1 * E2 - D2 * E1;
                            const double Det = Cx * F1 + Cy * F2 + Cz * F3;
                            if (Det < 0.0) { const int Tmp = Tet[2]; Tet[2] = Tet[3]; Tet[3] = Tmp; }
                            Out.Tets.push_back(Tet);
                        }
                    }
                }
            }
        }
    }

    FSmsThermoShockResult SmsThermoShockC4eFixed(double L, int N, double TEnd, double Dt,
        double T0, double Ts, double E, double Nu, double Alpha, double Rho, double Cp, double Kth)
    {
        FSmsThermoShockResult Out;
        if (!(L > 0.0) || N <= 0 || !(TEnd > 0.0) || !(Dt > 0.0) || !(E > 0.0) ||
            !(Rho > 0.0) || !(Cp > 0.0) || !(Kth > 0.0))
        {
            Out.Status = ESmsStatus::RejectedInvalidInput;
            return Out;
        }
        const double Dx = L / static_cast<double>(N);
        const double Diffusivity = Kth / (Rho * Cp);
        std::vector<double> T(static_cast<std::size_t>(N + 1), T0);
        T[0] = Ts;
        const int Steps = static_cast<int>(std::llround(TEnd / Dt));
        const double Rcoef = Dt * Diffusivity / (Dx * Dx);
        for (int Step = 0; Step < Steps; ++Step)
        {
            const int M = N;
            std::vector<double> Diag(static_cast<std::size_t>(M), 0.0);
            std::vector<double> Rhs(static_cast<std::size_t>(M), 0.0);
            for (int J = 0; J < M; ++J)
            {
                const int I = J + 1;
                Diag[static_cast<std::size_t>(J)] = 1.0 + (I < N ? 2.0 * Rcoef : Rcoef);
                Rhs[static_cast<std::size_t>(J)] = T[static_cast<std::size_t>(I)];
            }
            Rhs[0] += Rcoef * T[0];
            std::vector<double> Upper(static_cast<std::size_t>(M), -Rcoef);
            std::vector<double> Lower(static_cast<std::size_t>(M), -Rcoef);
            Lower[0] = 0.0; Upper[static_cast<std::size_t>(M - 1)] = 0.0;
            for (int J = 1; J < M; ++J)
            {
                const double Factor = Lower[static_cast<std::size_t>(J)] / Diag[static_cast<std::size_t>(J - 1)];
                Diag[static_cast<std::size_t>(J)] -= Factor * Upper[static_cast<std::size_t>(J - 1)];
                Rhs[static_cast<std::size_t>(J)] -= Factor * Rhs[static_cast<std::size_t>(J - 1)];
            }
            std::vector<double> X(static_cast<std::size_t>(M), 0.0);
            X[static_cast<std::size_t>(M - 1)] = Rhs[static_cast<std::size_t>(M - 1)] /
                Diag[static_cast<std::size_t>(M - 1)];
            for (int J = M - 2; J >= 0; --J)
            {
                X[static_cast<std::size_t>(J)] = (Rhs[static_cast<std::size_t>(J)] -
                    Upper[static_cast<std::size_t>(J)] * X[static_cast<std::size_t>(J + 1)]) /
                    Diag[static_cast<std::size_t>(J)];
            }
            for (int J = 0; J < M; ++J) T[static_cast<std::size_t>(J + 1)] = X[static_cast<std::size_t>(J)];
        }
        double SumSq = 0.0; int CntT = 0;
        for (int I = 0; I <= N; ++I)
        {
            const double X = L * I / static_cast<double>(N);
            if (X <= 0.06 + 1e-12)
            {
                const double TAn = 293.15 + 100.0 * std::erfc(X / (2.0 * std::sqrt(Diffusivity * TEnd)));
                const double D = T[static_cast<std::size_t>(I)] - TAn;
                SumSq += D * D; ++CntT;
            }
        }
        Out.L2ErfcRel = CntT > 0 ? std::sqrt(SumSq / static_cast<double>(CntT)) / 100.0 : 0.0;

        // Independent 3D tetrahedral linear thermoelastic solve (RD-2 rem_oracles box_mesh n x 1 x 1).
        const double Hy = 0.002;
        FSmsTetMesh Mesh;
        SmsBuildBoxMesh(L, Hy, Hy, N, 1, 1, Mesh);
        const int NN = static_cast<int>(Mesh.Nodes.size());
        const int NT = static_cast<int>(Mesh.Tets.size());
        const int NDof = 3 * NN;
        const double Lam = E * Nu / ((1.0 + Nu) * (1.0 - 2.0 * Nu));
        const double Mu = E / (2.0 * (1.0 + Nu));
        double Dmat[6][6] = {};
        for (int R = 0; R < 3; ++R) for (int C = 0; C < 3; ++C) Dmat[R][C] = Lam;
        Dmat[0][0] = Dmat[1][1] = Dmat[2][2] = Lam + 2.0 * Mu;
        Dmat[3][3] = Dmat[4][4] = Dmat[5][5] = Mu;
        std::vector<double> ElDT(static_cast<std::size_t>(NT), 0.0);
        for (int Ti = 0; Ti < NT; ++Ti)
        {
            double SumT = 0.0;
            for (int A = 0; A < 4; ++A)
            {
                const FSmsVec3& P = Mesh.Nodes[static_cast<std::size_t>(Mesh.Tets[static_cast<std::size_t>(Ti)][static_cast<std::size_t>(A)])];
                int Ix = static_cast<int>(std::llround(P.X / (L / static_cast<double>(N))));
                Ix = Ix < 0 ? 0 : (Ix > N ? N : Ix);
                SumT += T[static_cast<std::size_t>(Ix)] - T0;
            }
            ElDT[static_cast<std::size_t>(Ti)] = SumT * 0.25;
        }
        FSmsSymMatrix KMat;
        KMat.Reset(NDof);
        std::vector<double> FTherm(static_cast<std::size_t>(NDof), 0.0);
        for (int Ti = 0; Ti < NT; ++Ti)
        {
            FSmsVec3 P[4];
            for (int A = 0; A < 4; ++A) P[A] = Mesh.Nodes[static_cast<std::size_t>(Mesh.Tets[static_cast<std::size_t>(Ti)][static_cast<std::size_t>(A)])];
            double B[6][12];
            double Vol = 0.0;
            SmsTetB(P, B, Vol);
            if (!(Vol > 0.0)) continue;
            const double Eth[6] = {Alpha * ElDT[static_cast<std::size_t>(Ti)], Alpha * ElDT[static_cast<std::size_t>(Ti)],
                Alpha * ElDT[static_cast<std::size_t>(Ti)], 0.0, 0.0, 0.0};
            double DEth[6] = {0.0, 0.0, 0.0, 0.0, 0.0, 0.0};
            for (int R = 0; R < 6; ++R) for (int C = 0; C < 6; ++C) DEth[R] += Dmat[R][C] * Eth[C];
            // Ke = Vol * B^T D B; fe = Vol * B^T D e_th.
            int Dofs[12];
            for (int A = 0; A < 4; ++A)
            {
                const int Node = Mesh.Tets[static_cast<std::size_t>(Ti)][static_cast<std::size_t>(A)];
                Dofs[3 * A] = 3 * Node; Dofs[3 * A + 1] = 3 * Node + 1; Dofs[3 * A + 2] = 3 * Node + 2;
            }
            double DB[6][12];
            for (int R = 0; R < 6; ++R) for (int C = 0; C < 12; ++C)
            {
                double Sum = 0.0;
                for (int M = 0; M < 6; ++M) Sum += Dmat[R][M] * B[M][C];
                DB[R][C] = Sum;
            }
            double Ke[12][12];
            for (int A = 0; A < 12; ++A)
            {
                for (int C = 0; C < 12; ++C)
                {
                    double Sum = 0.0;
                    for (int R = 0; R < 6; ++R) Sum += B[R][A] * DB[R][C];
                    Ke[A][C] = Sum * Vol;
                }
                double Fsum = 0.0;
                for (int R = 0; R < 6; ++R) Fsum += B[R][A] * DEth[R];
                FTherm[static_cast<std::size_t>(Dofs[A])] += Vol * Fsum;
            }
            for (int A = 0; A < 12; ++A) for (int C = 0; C < 12; ++C)
            {
                if (Dofs[A] <= Dofs[C]) KMat.Add(Dofs[A], Dofs[C], Ke[A][C]);
            }
        }
        std::vector<char> Fixed(static_cast<std::size_t>(NDof), 0);
        for (int I = 0; I < NN; ++I) { Fixed[static_cast<std::size_t>(3 * I + 1)] = 1; Fixed[static_cast<std::size_t>(3 * I + 2)] = 1; }
        int Origin = 0;
        double Best = 1e300;
        for (int I = 0; I < NN; ++I)
        {
            const FSmsVec3& P = Mesh.Nodes[static_cast<std::size_t>(I)];
            const double D2 = P.X * P.X + P.Y * P.Y + P.Z * P.Z;
            if (D2 < Best) { Best = D2; Origin = I; }
        }
        Fixed[static_cast<std::size_t>(3 * Origin)] = 1;
        std::vector<double> FixedVals(static_cast<std::size_t>(NDof), 0.0);
        std::vector<double> U;
        FSmsSolveOutcome Outcome;
        if (!SmsSolveDirichlet(KMat, FTherm, Fixed, FixedVals, 0.0, 1e-14, U, Outcome))
        {
            Out.Status = ESmsStatus::SolverFailed;
            Out.TSurface_K = T[0]; Out.TBack_K = T[N]; Out.Diffusivity_m2s = Diffusivity;
            return Out;
        }
        std::vector<double> Syy(static_cast<std::size_t>(NT), 0.0);
        std::vector<double> XC(static_cast<std::size_t>(NT), 0.0);
        for (int Ti = 0; Ti < NT; ++Ti)
        {
            FSmsVec3 P[4];
            int Dofs[12];
            double XSum = 0.0;
            for (int A = 0; A < 4; ++A)
            {
                const int Node = Mesh.Tets[static_cast<std::size_t>(Ti)][static_cast<std::size_t>(A)];
                P[A] = Mesh.Nodes[static_cast<std::size_t>(Node)];
                XSum += P[A].X;
                Dofs[3 * A] = 3 * Node; Dofs[3 * A + 1] = 3 * Node + 1; Dofs[3 * A + 2] = 3 * Node + 2;
            }
            XC[static_cast<std::size_t>(Ti)] = XSum * 0.25;
            double B[6][12];
            double Vol = 0.0;
            SmsTetB(P, B, Vol);
            double Ue[12];
            for (int A = 0; A < 12; ++A) Ue[A] = U[static_cast<std::size_t>(Dofs[A])];
            double Eps[6] = {0.0, 0.0, 0.0, 0.0, 0.0, 0.0};
            for (int R = 0; R < 6; ++R) for (int A = 0; A < 12; ++A) Eps[R] += B[R][A] * Ue[A];
            const double EthY = Alpha * ElDT[static_cast<std::size_t>(Ti)];
            const double EpsEl[6] = {Eps[0] - EthY, Eps[1] - EthY, Eps[2] - EthY, Eps[3], Eps[4], Eps[5]};
            double Sig[6] = {0.0, 0.0, 0.0, 0.0, 0.0, 0.0};
            for (int R = 0; R < 6; ++R) for (int C = 0; C < 6; ++C) Sig[R] += Dmat[R][C] * EpsEl[C];
            Syy[static_cast<std::size_t>(Ti)] = Sig[1];
        }
        std::vector<double> Ux;
        for (int Ti = 0; Ti < NT; ++Ti)
        {
            bool bFound = false;
            for (double V : Ux) if (std::fabs(V - XC[static_cast<std::size_t>(Ti)]) <= 1e-12) { bFound = true; break; }
            if (!bFound) Ux.push_back(XC[static_cast<std::size_t>(Ti)]);
        }
        std::sort(Ux.begin(), Ux.end());
        int IdxA = 0, IdxB = -1;
        for (int Ti = 0; Ti < NT; ++Ti)
        {
            if (std::fabs(XC[static_cast<std::size_t>(Ti)] - Ux[0]) <= 1e-12) { IdxA = Ti; break; }
        }
        if (Ux.size() > 1)
        {
            for (int Ti = 0; Ti < NT; ++Ti)
            {
                if (std::fabs(XC[static_cast<std::size_t>(Ti)] - Ux[1]) <= 1e-12) { IdxB = Ti; break; }
            }
        }
        if (IdxB < 0) IdxB = IdxA;
        const double Syy0 = Syy[static_cast<std::size_t>(IdxA)];
        const double TC0 = ElDT[static_cast<std::size_t>(IdxA)] + T0;
        const double OracleC0 = -E * Alpha * (TC0 - T0) / (1.0 - Nu);
        const double X1 = XC[static_cast<std::size_t>(IdxA)], X2 = XC[static_cast<std::size_t>(IdxB)];
        const double S1 = Syy[static_cast<std::size_t>(IdxA)], S2 = Syy[static_cast<std::size_t>(IdxB)];
        const double SyyExtrap = S1 + (S2 - S1) * (0.0 - X1) / (X2 - X1);
        const double OracleSurface = -E * Alpha * (T[0] - T0) / (1.0 - Nu);
        Out.bOk = true;
        Out.TSurface_K = T[0];
        Out.TBack_K = T[N];
        Out.Diffusivity_m2s = Diffusivity;
        Out.FirstElementT_K = TC0;
        Out.FirstElementSyyFem_Pa = Syy0;
        Out.FirstElementOracle_Pa = OracleC0;
        Out.FirstElementRelErr = std::fabs(Syy0 - OracleC0) / std::fabs(OracleC0);
        Out.SurfaceSyyExtrapFem_Pa = SyyExtrap;
        Out.OraclePlaneStrainSurface_Pa = OracleSurface;
        Out.SurfaceExtrapRelErr = std::fabs(SyyExtrap - OracleSurface) / std::fabs(OracleSurface);
        Out.Status = ESmsStatus::Measured;
        return Out;
    }
}
