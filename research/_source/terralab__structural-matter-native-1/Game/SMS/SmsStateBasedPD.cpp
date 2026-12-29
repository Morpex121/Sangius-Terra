#include "SMS/SmsPeridynamics.h"

#include <algorithm>
#include <cmath>

namespace SmsNative
{
    namespace
    {
        struct FSmsStateBasedOperator
        {
            std::vector<FVec2> X;
            std::vector<int> Bi, Bj;
            std::vector<double> V, L0, Nx, Ny, W, Mi, Aij, Aji, Cij;
            double K2 = 0.0, Mu = 0.0;

            void Init(const std::vector<FVec2>& InX, const std::vector<int>& InBi,
                const std::vector<int>& InBj, const std::vector<double>& InV, double InK2, double InMu)
            {
                X = InX; Bi = InBi; Bj = InBj; V = InV; K2 = InK2; Mu = InMu;
                const int NB = static_cast<int>(Bi.size());
                const int N = static_cast<int>(X.size());
                L0.resize(static_cast<std::size_t>(NB)); Nx.resize(static_cast<std::size_t>(NB));
                Ny.resize(static_cast<std::size_t>(NB)); W.resize(static_cast<std::size_t>(NB));
                Mi.assign(static_cast<std::size_t>(N), 0.0);
                Aij.resize(static_cast<std::size_t>(NB)); Aji.resize(static_cast<std::size_t>(NB));
                Cij.resize(static_cast<std::size_t>(NB));
                for (int M = 0; M < NB; ++M)
                {
                    const FVec2 R = X[static_cast<std::size_t>(Bj[M])] - X[static_cast<std::size_t>(Bi[M])];
                    const double L = SmsNorm(R);
                    L0[M] = L; Nx[M] = R.X / L; Ny[M] = R.Y / L; W[M] = L * L;
                    Mi[static_cast<std::size_t>(Bi[M])] += W[M] * V[static_cast<std::size_t>(Bj[M])];
                    Mi[static_cast<std::size_t>(Bj[M])] += W[M] * V[static_cast<std::size_t>(Bi[M])];
                }
                for (double& Z : Mi) Z = std::max(Z, 1e-30);
                for (int M = 0; M < NB; ++M)
                {
                    const int I = Bi[M], J = Bj[M];
                    Aij[M] = 2.0 * W[M] * V[static_cast<std::size_t>(J)] / Mi[static_cast<std::size_t>(I)];
                    Aji[M] = 2.0 * W[M] * V[static_cast<std::size_t>(I)] / Mi[static_cast<std::size_t>(J)];
                    const double Bij = V[static_cast<std::size_t>(I)] * 4.0 * Mu * W[M] *
                        V[static_cast<std::size_t>(J)] / Mi[static_cast<std::size_t>(I)];
                    const double Bji = V[static_cast<std::size_t>(J)] * 4.0 * Mu * W[M] *
                        V[static_cast<std::size_t>(I)] / Mi[static_cast<std::size_t>(J)];
                    Cij[M] = Bij + Bji;
                }
            }

            void Evaluate(const std::vector<FVec2>& U, std::vector<FVec2>& OutF,
                const std::vector<double>* InThetaBase = nullptr) const
            {
                const int N = static_cast<int>(X.size());
                const int NB = static_cast<int>(Bi.size());
                OutF.assign(static_cast<std::size_t>(N), FVec2(0.0, 0.0));
                std::vector<double> S(static_cast<std::size_t>(NB), 0.0);
                std::vector<double> Theta(static_cast<std::size_t>(N), 0.0);
                for (int M = 0; M < NB; ++M)
                {
                    const FVec2 Du = U[static_cast<std::size_t>(Bj[M])] - U[static_cast<std::size_t>(Bi[M])];
                    S[M] = (Nx[M] * Du.X + Ny[M] * Du.Y) / L0[M];
                    Theta[static_cast<std::size_t>(Bi[M])] += 2.0 * W[M] * S[M] * V[static_cast<std::size_t>(Bj[M])] /
                        Mi[static_cast<std::size_t>(Bi[M])];
                    Theta[static_cast<std::size_t>(Bj[M])] += 2.0 * W[M] * S[M] * V[static_cast<std::size_t>(Bi[M])] /
                        Mi[static_cast<std::size_t>(Bj[M])];
                }
                (void)InThetaBase;
                std::vector<double> R(static_cast<std::size_t>(N), 0.0);
                for (int I = 0; I < N; ++I) R[static_cast<std::size_t>(I)] = V[static_cast<std::size_t>(I)] * K2 * Theta[static_cast<std::size_t>(I)];
                for (int M = 0; M < NB; ++M)
                {
                    const double E = S[M] - 0.25 * (Theta[static_cast<std::size_t>(Bi[M])] + Theta[static_cast<std::size_t>(Bj[M])]);
                    R[static_cast<std::size_t>(Bi[M])] -= 0.5 * Cij[M] * E;
                    R[static_cast<std::size_t>(Bj[M])] -= 0.5 * Cij[M] * E;
                }
                for (int M = 0; M < NB; ++M)
                {
                    const double E = S[M] - 0.25 * (Theta[static_cast<std::size_t>(Bi[M])] + Theta[static_cast<std::size_t>(Bj[M])]);
                    const double P = 2.0 * Cij[M] * E + R[static_cast<std::size_t>(Bi[M])] * Aij[M] +
                        R[static_cast<std::size_t>(Bj[M])] * Aji[M];
                    const FVec2 G(Nx[M] / L0[M], Ny[M] / L0[M]);
                    const FVec2 Fp = G * P;
                    OutF[static_cast<std::size_t>(Bi[M])] += Fp;
                    OutF[static_cast<std::size_t>(Bj[M])] -= Fp;
                }
            }

            void VirialStress(const std::vector<FVec2>& U, std::vector<std::array<double, 3>>& OutSig) const
            {
                const int N = static_cast<int>(X.size());
                const int NB = static_cast<int>(Bi.size());
                OutSig.assign(static_cast<std::size_t>(N), std::array<double, 3>{{0.0, 0.0, 0.0}});
                std::vector<double> S(static_cast<std::size_t>(NB), 0.0);
                std::vector<double> Theta(static_cast<std::size_t>(N), 0.0);
                for (int M = 0; M < NB; ++M)
                {
                    const FVec2 Du = U[static_cast<std::size_t>(Bj[M])] - U[static_cast<std::size_t>(Bi[M])];
                    S[M] = (Nx[M] * Du.X + Ny[M] * Du.Y) / L0[M];
                    Theta[static_cast<std::size_t>(Bi[M])] += 2.0 * W[M] * S[M] * V[static_cast<std::size_t>(Bj[M])] /
                        Mi[static_cast<std::size_t>(Bi[M])];
                    Theta[static_cast<std::size_t>(Bj[M])] += 2.0 * W[M] * S[M] * V[static_cast<std::size_t>(Bi[M])] /
                        Mi[static_cast<std::size_t>(Bj[M])];
                }
                std::vector<double> R(static_cast<std::size_t>(N), 0.0);
                for (int I = 0; I < N; ++I) R[static_cast<std::size_t>(I)] = V[static_cast<std::size_t>(I)] * K2 * Theta[static_cast<std::size_t>(I)];
                for (int M = 0; M < NB; ++M)
                {
                    const double E = S[M] - 0.25 * (Theta[static_cast<std::size_t>(Bi[M])] + Theta[static_cast<std::size_t>(Bj[M])]);
                    R[static_cast<std::size_t>(Bi[M])] -= 0.5 * Cij[M] * E;
                    R[static_cast<std::size_t>(Bj[M])] -= 0.5 * Cij[M] * E;
                }
                for (int M = 0; M < NB; ++M)
                {
                    const double E = S[M] - 0.25 * (Theta[static_cast<std::size_t>(Bi[M])] + Theta[static_cast<std::size_t>(Bj[M])]);
                    const double P = 2.0 * Cij[M] * E + R[static_cast<std::size_t>(Bi[M])] * Aij[M] +
                        R[static_cast<std::size_t>(Bj[M])] * Aji[M];
                    const FVec2 G(Nx[M] / L0[M], Ny[M] / L0[M]);
                    const FVec2 Fp = G * P;
                    const FVec2 Xi = X[static_cast<std::size_t>(Bj[M])] - X[static_cast<std::size_t>(Bi[M])];
                    const double Pxx = Fp.X * Xi.X;
                    const double Pyy = Fp.Y * Xi.Y;
                    const double Pxy = Fp.X * Xi.Y;
                    for (int End = 0; End < 2; ++End)
                    {
                        const int Node = End == 0 ? Bi[M] : Bj[M];
                        OutSig[static_cast<std::size_t>(Node)][0] += Pxx;
                        OutSig[static_cast<std::size_t>(Node)][1] += Pyy;
                        OutSig[static_cast<std::size_t>(Node)][2] += Pxy;
                    }
                }
                for (int I = 0; I < N; ++I)
                {
                    const double Denom = 2.0 * V[static_cast<std::size_t>(I)];
                    for (int C = 0; C < 3; ++C) OutSig[static_cast<std::size_t>(I)][static_cast<std::size_t>(C)] /= Denom;
                }
            }

            void LocalStress(const std::vector<FVec2>& U, std::vector<std::array<double, 3>>& OutSig,
                double E, double Nu) const
            {
                const int N = static_cast<int>(X.size());
                const int NB = static_cast<int>(Bi.size());
                struct FMat2 { double A11 = 0, A12 = 0, A22 = 0, B11 = 0, B12 = 0, B21 = 0, B22 = 0; };
                std::vector<FMat2> Acc(static_cast<std::size_t>(N));
                for (int M = 0; M < NB; ++M)
                {
                    const FVec2 DX = X[static_cast<std::size_t>(Bj[M])] - X[static_cast<std::size_t>(Bi[M])];
                    const FVec2 Du = U[static_cast<std::size_t>(Bj[M])] - U[static_cast<std::size_t>(Bi[M])];
                    for (int End = 0; End < 2; ++End)
                    {
                        FMat2& A = Acc[static_cast<std::size_t>(End == 0 ? Bi[M] : Bj[M])];
                        A.A11 += DX.X * DX.X; A.A12 += DX.X * DX.Y; A.A22 += DX.Y * DX.Y;
                        A.B11 += DX.X * Du.X; A.B12 += DX.X * Du.Y;
                        A.B21 += DX.Y * Du.X; A.B22 += DX.Y * Du.Y;
                    }
                }
                const double Fac = E / (1.0 - Nu * Nu);
                const double Mu = E / (2.0 * (1.0 + Nu));
                OutSig.assign(static_cast<std::size_t>(N), std::array<double, 3>{{0.0, 0.0, 0.0}});
                for (int I = 0; I < N; ++I)
                {
                    const FMat2& A = Acc[static_cast<std::size_t>(I)];
                    const double A11 = A.A11 + 1e-18, A12 = A.A12, A22 = A.A22 + 1e-18;
                    const double Det = A11 * A22 - A12 * A12;
                    if (!(std::fabs(Det) > 1e-40)) continue;
                    const double I11 = A22 / Det, I12 = -A12 / Det, I22 = A11 / Det;
                    const double GT11 = I11 * A.B11 + I12 * A.B21;
                    const double GT12 = I11 * A.B12 + I12 * A.B22;
                    const double GT21 = I12 * A.B11 + I22 * A.B21;
                    const double GT22 = I12 * A.B12 + I22 * A.B22;
                    const double G00 = GT11, G01 = GT21, G10 = GT12, G11 = GT22;
                    const double Exx = G00, Eyy = G11, Exy = 0.5 * (G01 + G10);
                    OutSig[static_cast<std::size_t>(I)][0] = Fac * (Exx + Nu * Eyy);
                    OutSig[static_cast<std::size_t>(I)][1] = Fac * (Eyy + Nu * Exx);
                    OutSig[static_cast<std::size_t>(I)][2] = 2.0 * Mu * Exy;
                }
            }
        };

        void SmsCgStateBased(const FSmsStateBasedOperator& Op, const std::vector<FVec2>& UBase,
            const std::vector<int>& FreeDofs, const std::vector<double>& Rhs,
            std::vector<double>& OutX, int MaxIter, double Tol, int& OutIters, double& OutRelRes)
        {
            const int NF = static_cast<int>(FreeDofs.size());
            const int N = static_cast<int>(Op.X.size());
            OutX.assign(static_cast<std::size_t>(NF), 0.0);
            auto ApplyFree = [&Op, N, &FreeDofs](const std::vector<double>& InX)
            {
                std::vector<FVec2> U(static_cast<std::size_t>(N), FVec2(0.0, 0.0));
                for (int K = 0; K < static_cast<int>(FreeDofs.size()); ++K)
                {
                    const int D = FreeDofs[static_cast<std::size_t>(K)];
                    if ((D & 1) == 0) U[static_cast<std::size_t>(D / 2)].X = InX[static_cast<std::size_t>(K)];
                    else U[static_cast<std::size_t>(D / 2)].Y = InX[static_cast<std::size_t>(K)];
                }
                std::vector<FVec2> F;
                Op.Evaluate(U, F);
                std::vector<double> Out(static_cast<std::size_t>(NF), 0.0);
                for (int K = 0; K < NF; ++K)
                {
                    const int D = FreeDofs[static_cast<std::size_t>(K)];
                    const FVec2& Fi = F[static_cast<std::size_t>(D / 2)];
                    Out[static_cast<std::size_t>(K)] = -((D & 1) == 0 ? Fi.X : Fi.Y);
                }
                return Out;
            };
            std::vector<double> R = Rhs;
            std::vector<double> P = R;
            std::vector<double> Ap = ApplyFree(P);
            double Rs = 0.0, BNorm2 = 0.0;
            for (int K = 0; K < NF; ++K)
            {
                Rs += R[static_cast<std::size_t>(K)] * R[static_cast<std::size_t>(K)];
                BNorm2 += Rhs[static_cast<std::size_t>(K)] * Rhs[static_cast<std::size_t>(K)];
            }
            const double BNorm = std::sqrt(BNorm2);
            if (BNorm < 1e-30)
            {
                OutIters = 0; OutRelRes = 0.0; (void)UBase; return;
            }
            OutIters = 0; OutRelRes = 1.0;
            for (int It = 1; It <= MaxIter; ++It)
            {
                double Denom = 0.0;
                for (int K = 0; K < NF; ++K) Denom += P[static_cast<std::size_t>(K)] * Ap[static_cast<std::size_t>(K)];
                if (Denom <= 1e-300)
                {
                    OutIters = It; break;
                }
                const double Alpha = Rs / Denom;
                for (int K = 0; K < NF; ++K)
                {
                    OutX[static_cast<std::size_t>(K)] += Alpha * P[static_cast<std::size_t>(K)];
                    R[static_cast<std::size_t>(K)] -= Alpha * Ap[static_cast<std::size_t>(K)];
                }
                double RsNew = 0.0;
                for (int K = 0; K < NF; ++K) RsNew += R[static_cast<std::size_t>(K)] * R[static_cast<std::size_t>(K)];
                OutIters = It;
                OutRelRes = std::sqrt(RsNew) / BNorm;
                if (OutRelRes <= Tol) break;
                const double Beta = RsNew / std::max(Rs, 1e-300);
                for (int K = 0; K < NF; ++K) P[static_cast<std::size_t>(K)] = R[static_cast<std::size_t>(K)] + Beta * P[static_cast<std::size_t>(K)];
                Rs = RsNew;
                Ap = ApplyFree(P);
            }
            (void)UBase;
        }
    }

    std::vector<FVec2> SmsStateBasedForce(const std::vector<FVec2>& X,
        const std::vector<int>& Bi, const std::vector<int>& Bj, const std::vector<double>& V,
        double K2, double Mu, const std::vector<FVec2>& U)
    {
        FSmsStateBasedOperator Op;
        Op.Init(X, Bi, Bj, V, K2, Mu);
        std::vector<FVec2> F;
        Op.Evaluate(U, F);
        return F;
    }

    FSmsStateBasedCheck SmsRunStateBasedAffineCheck()
    {
        FSmsStateBasedCheck Out;
        const double Dx = 0.025, Delta = 0.075, E = 30.0e9, Nu = 1.0 / 3.0, Epsilon = 0.002;
        const FSmsPdMesh Mesh = SmsBuildPdStrip(0.5, 0.5, Dx, Delta, 1.0);
        const int N = static_cast<int>(Mesh.Nodes.size());
        const double K2 = E / (2.0 * (1.0 - Nu));
        const double Mu = E / (2.0 * (1.0 + Nu));
        FSmsStateBasedOperator Op;
        Op.Init(Mesh.Nodes, Mesh.Bi, Mesh.Bj, Mesh.Volume, K2, Mu);
        double X0 = Mesh.Nodes[0].X, X1 = Mesh.Nodes[0].X, Y0 = Mesh.Nodes[0].Y, Y1 = Mesh.Nodes[0].Y;
        for (const FVec2& P : Mesh.Nodes)
        {
            X0 = std::min(X0, P.X); X1 = std::max(X1, P.X);
            Y0 = std::min(Y0, P.Y); Y1 = std::max(Y1, P.Y);
        }
        const double Bw = 0.6 * Dx;
        std::vector<char> IsFixed(static_cast<std::size_t>(2 * N), 0);
        std::vector<double> FixedDofVals(static_cast<std::size_t>(2 * N), 0.0);
        std::vector<FVec2> U0(static_cast<std::size_t>(N), FVec2(0.0, 0.0));
        std::vector<FVec2> UAff(static_cast<std::size_t>(N), FVec2(0.0, 0.0));
        const double Cx = 0.5 * (X0 + X1), Cy = 0.5 * (Y0 + Y1);
        for (int I = 0; I < N; ++I)
        {
            const FVec2& P = Mesh.Nodes[static_cast<std::size_t>(I)];
            const double Ux = Epsilon * (P.X - Cx);
            const double Uy = -Nu * Epsilon * (P.Y - Cy);
            UAff[static_cast<std::size_t>(I)] = FVec2(Ux, Uy);
            const bool bBnd = (P.X <= X0 + Bw) || (P.X >= X1 - Bw) ||
                (std::fabs(P.Y - Y0) < 1e-9) || (std::fabs(P.Y - Y1) < 1e-9);
            if (bBnd)
            {
                IsFixed[static_cast<std::size_t>(2 * I)] = 1;
                IsFixed[static_cast<std::size_t>(2 * I + 1)] = 1;
                FixedDofVals[static_cast<std::size_t>(2 * I)] = Ux;
                FixedDofVals[static_cast<std::size_t>(2 * I + 1)] = Uy;
                U0[static_cast<std::size_t>(I)] = FVec2(Ux, Uy);
            }
        }
        std::vector<int> FreeDofs;
        for (int D = 0; D < 2 * N; ++D) if (!IsFixed[static_cast<std::size_t>(D)]) FreeDofs.push_back(D);
        std::vector<FVec2> F0;
        Op.Evaluate(U0, F0);
        std::vector<double> Rhs(FreeDofs.size(), 0.0);
        for (std::size_t K = 0; K < FreeDofs.size(); ++K)
        {
            const int D = FreeDofs[K];
            const FVec2& Fi = F0[static_cast<std::size_t>(D / 2)];
            Rhs[K] = (D & 1) == 0 ? Fi.X : Fi.Y;
        }
        std::vector<double> XFree;
        SmsCgStateBased(Op, U0, FreeDofs, Rhs, XFree, 4000, 1e-10, Out.CgIters, Out.RelRes);
        std::vector<FVec2> U = U0;
        for (std::size_t K = 0; K < FreeDofs.size(); ++K)
        {
            const int D = FreeDofs[K];
            if ((D & 1) == 0) U[static_cast<std::size_t>(D / 2)].X = XFree[K];
            else U[static_cast<std::size_t>(D / 2)].Y = XFree[K];
        }
        double MaxDiff = 0.0, MaxUx = 0.0;
        for (int I = 0; I < N; ++I)
        {
            const FVec2 D = U[static_cast<std::size_t>(I)] - UAff[static_cast<std::size_t>(I)];
            MaxDiff = std::max(MaxDiff, std::max(std::fabs(D.X), std::fabs(D.Y)));
            MaxUx = std::max(MaxUx, std::fabs(UAff[static_cast<std::size_t>(I)].X));
        }
        Out.URelErr = MaxDiff / std::max(MaxUx, 1e-30);
        std::vector<std::array<double, 3>> SigVir, SigLocal;
        Op.VirialStress(U, SigVir);
        Op.LocalStress(U, SigLocal, E, Nu);
        std::vector<FVec2> F;
        Op.Evaluate(U, F);
        double FScale = 0.0;
        for (const FVec2& Fi : F) FScale = std::max(FScale, std::max(std::fabs(Fi.X), std::fabs(Fi.Y)));
        FScale += 1e-30;
        double FreeMax = 0.0;
        for (int D : FreeDofs)
        {
            const FVec2& Fi = F[static_cast<std::size_t>(D / 2)];
            FreeMax = std::max(FreeMax, std::fabs((D & 1) == 0 ? Fi.X : Fi.Y));
        }
        Out.ForceBalanceFreeRel = FreeMax / FScale;
        std::vector<FVec2> URigid(static_cast<std::size_t>(N));
        for (int I = 0; I < N; ++I)
        {
            const FVec2& P = Mesh.Nodes[static_cast<std::size_t>(I)];
            URigid[static_cast<std::size_t>(I)] = FVec2(1.0 - 1e-6 * P.Y, -0.5 + 1e-6 * P.X);
        }
        std::vector<FVec2> FRigid;
        Op.Evaluate(URigid, FRigid);
        double RigidMax = 0.0;
        for (const FVec2& Fi : FRigid) RigidMax = std::max(RigidMax, std::max(std::fabs(Fi.X), std::fabs(Fi.Y)));
        Out.RigidMotionForceRel = RigidMax / FScale;
        FVec2 SumF(0.0, 0.0);
        for (const FVec2& Fi : F) SumF += Fi;
        Out.TotalInternalForceRel = SmsNorm(SumF) / FScale;
        double SumSxxL = 0.0, SumSxxV = 0.0, SumSyyV = 0.0;
        int Cnt = 0;
        for (int I = 0; I < N; ++I)
        {
            const FVec2& P = Mesh.Nodes[static_cast<std::size_t>(I)];
            if (P.X > X0 + 0.3 * (X1 - X0) && P.X < X0 + 0.7 * (X1 - X0) &&
                P.Y > Y0 + 0.3 * (Y1 - Y0) && P.Y < Y0 + 0.7 * (Y1 - Y0))
            {
                SumSxxL += SigLocal[static_cast<std::size_t>(I)][0];
                SumSxxV += SigVir[static_cast<std::size_t>(I)][0];
                SumSyyV += SigVir[static_cast<std::size_t>(I)][1];
                ++Cnt;
            }
        }
        const double Denom = std::max(E * Epsilon, 1e-30) * std::max(Cnt, 1);
        Out.SxxLocal = SumSxxL / Denom;
        Out.SxxVirial = SumSxxV / Denom;
        Out.SyyVirial = SumSyyV / Denom;
        Out.bAffinePass = (Out.URelErr <= 1e-3 && std::fabs(Out.SxxVirial - 1.0) <= 0.05);
        Out.bOk = true;
        Out.Status = Out.bAffinePass ? ESmsStatus::Pass : ESmsStatus::Fail;
        return Out;
    }
}
