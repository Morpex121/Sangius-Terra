// SPARSE-FIELD-FINAL-RD-1: matrix-free 2-D SPD elliptic operators and solvers
// (Jacobi, CG, geometric multigrid V-cycle, MG-preconditioned CG). Dirichlet
// node-centered manufactured Poisson and variable-coefficient/Neumann tests.
// Offline SYNTHETIC_REFERENCE; no production code.
#pragma once
#include "common.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace SparseRD
{
enum SolverMutation : uint32_t
{
    SolMutNone = 0,
    SolMutWrongCoeff = 1u << 0,       // interior conductance forced harmonic?/1.0
    SolMutFalseResidual = 1u << 1,    // reports residual scaled 1e-12 while unconverged
    SolMutBypassNonSPD = 1u << 2,     // runs CG on non-symmetric operator
    SolMutIgnoreNeumannCompat = 1u << 3, // skips zero-mean RHS check
    SolMutWrongNullspace = 1u << 4    // adds wrong constant / shifts solution
};

struct Op2D
{
    int N = 0;
    double h = 0.0;
    std::vector<double> K; // node conductivity; empty -> 1
    bool bDirichlet = true; // Dirichlet u=0 or pure Neumann (zero flux)
    bool bSymmetric = true;
    bool bAdvectionSkew = false; // mutation/support for non-SPD guard test
    uint32_t Mut = SolMutNone;

    void Init(int InN, const std::vector<double>& InK, bool bInDirichlet)
    {
        N = InN; h = 1.0 / (N + 1); K = InK; bDirichlet = bInDirichlet; bSymmetric = true; bAdvectionSkew = false;
    }
    double KAt(int X, int Y) const { return K.empty() ? 1.0 : K[Y * N + X]; }
    double KFace(double A, double B) const
    {
        if (Mut & SolMutWrongCoeff) return 1.0; // MUTATION: ignores variable coefficient
        return (A > 0 && B > 0) ? 2.0 * A * B / (A + B) : 0.0;
    }
    int Idx(int X, int Y) const { return Y * N + X; }
    // y = A*x; symmetric SPD for bSymmetric && no skew; includes Dirichlet boundary term.
    void Apply(const std::vector<double>& X, std::vector<double>& Y, double SkewAlpha = 0.0) const
    {
        Y.assign(static_cast<size_t>(N) * N, 0.0);
        const double InvH2 = 1.0 / (h * h);
        for (int Iy = 0; Iy < N; ++Iy) for (int Ix = 0; Ix < N; ++Ix)
        {
            const int I = Idx(Ix, Iy);
            const double Xc = X[I];
            const double Kc = KAt(Ix, Iy);
            double Diag = 0.0, Sum = 0.0;
            auto AddFace = [&](int Jx, int Jy, bool bInside)
            {
                if (bInside)
                {
                    const double Kf = KFace(Kc, KAt(Jx, Jy));
                    Diag += Kf; Sum += Kf * X[Idx(Jx, Jy)];
                }
                else if (bDirichlet)
                {
                    Diag += Kc; // boundary value 0 at distance h
                }
            };
            AddFace(Ix - 1, Iy, Ix > 0); AddFace(Ix + 1, Iy, Ix + 1 < N);
            AddFace(Ix, Iy - 1, Iy > 0); AddFace(Ix, Iy + 1, Iy + 1 < N);
            double Val = (Diag * Xc - Sum) * InvH2;
            if (bAdvectionSkew || SkewAlpha != 0.0)
            {
                // Non-symmetric skew term (only for guard mutation test).
                const double S = SkewAlpha == 0.0 ? 1.0 : SkewAlpha;
                const int Xr = std::min(Ix + 1, N - 1), Yr = Iy;
                Val += S * (X[Idx(Xr, Yr)] - X[Idx(std::max(Ix - 1, 0), Iy)]) / (2.0 * h);
            }
            Y[I] = Val;
        }
    }
    void Diagonal(std::vector<double>& D) const
    {
        D.assign(static_cast<size_t>(N) * N, 0.0);
        const double InvH2 = 1.0 / (h * h);
        for (int Iy = 0; Iy < N; ++Iy) for (int Ix = 0; Ix < N; ++Ix)
        {
            const double Kc = KAt(Ix, Iy);
            double Diag = 0.0;
            auto F = [&](int Jx, int Jy, bool bIn) { if (bIn) Diag += KFace(Kc, KAt(Jx, Jy)); else if (bDirichlet) Diag += Kc; };
            F(Ix - 1, Iy, Ix > 0); F(Ix + 1, Iy, Ix + 1 < N); F(Ix, Iy - 1, Iy > 0); F(Ix, Iy + 1, Iy + 1 < N);
            D[Idx(Ix, Iy)] = std::max(1e-30, Diag * InvH2);
        }
    }
    double Dot(const std::vector<double>& A, const std::vector<double>& B) const
    {
        double S = 0; for (size_t I = 0; I < A.size(); ++I) S += A[I] * B[I]; return S;
    }
};

struct SolveInfo
{
    bool bOk = false;
    bool bRejectedNonSPD = false;
    bool bRejectedIncompatible = false;
    long long Iterations = 0;
    double ReportedResidual = 0.0, TrueResidual = 0.0;
    std::string Reason;
};

inline double VecNorm(const std::vector<double>& V) { double S = 0; for (double X : V) S += X * X; return std::sqrt(S); }
inline void ResidualOf(const Op2D& Op, const std::vector<double>& X, const std::vector<double>& B, std::vector<double>& R, double* RelOut = nullptr)
{
    Op.Apply(X, R);
    double RN = 0, BN = 0;
    for (size_t I = 0; I < R.size(); ++I) { R[I] = B[I] - R[I]; RN += R[I] * R[I]; BN += B[I] * B[I]; }
    if (RelOut) *RelOut = std::sqrt(RN) / std::max(1e-300, std::sqrt(BN));
}

// Weighted Jacobi / Richardson preconditioner baseline.
inline SolveInfo SolveJacobi(const Op2D& Op, const std::vector<double>& B, std::vector<double>& X, double Tol, int MaxIter)
{
    SolveInfo Info;
    const size_t Nn = B.size();
    X.assign(Nn, 0.0);
    std::vector<double> D, R, AX;
    Op.Diagonal(D);
    const double Omega = 0.8;
    Info.bOk = true;
    double Rel = 1.0;
    for (int It = 0; It < MaxIter; ++It)
    {
        ResidualOf(Op, X, B, R, &Rel);
        if (Rel <= Tol) { Info.Iterations = It; Info.TrueResidual = Rel; Info.ReportedResidual = Rel; return Info; }
        Op.Apply(X, AX);
        for (size_t I = 0; I < Nn; ++I) X[I] += Omega * (B[I] - AX[I]) / D[I];
        ++Info.Iterations;
    }
    ResidualOf(Op, X, B, R, &Rel); Info.TrueResidual = Rel; Info.ReportedResidual = Rel; Info.bOk = Rel <= Tol;
    return Info;
}

// SPD preconditioned CG (Jacobi or caller-provided symmetric preconditioner).
template <class PrecondFn>
inline SolveInfo SolveCG(const Op2D& Op, const std::vector<double>& B, std::vector<double>& X, double Tol, int MaxIter,
    PrecondFn&& Precond, uint32_t Mut = SolMutNone)
{
    SolveInfo Info;
    if (!Op.bSymmetric && !(Mut & SolMutBypassNonSPD))
    {
        Info.bRejectedNonSPD = true; Info.Reason = "CG_REJECTED_NON_SPD"; return Info;
    }
    double Mean = 0; for (double V : B) Mean += V; Mean /= std::max<size_t>(1, B.size());
    if (!Op.bDirichlet && !(Mut & SolMutIgnoreNeumannCompat))
    {
        if (std::fabs(Mean) * B.size() > 1e-10 * std::max(1.0, VecNorm(B) * std::sqrt(static_cast<double>(B.size()))))
        {
            Info.bRejectedIncompatible = true; Info.Reason = "NEUMANN_INCOMPATIBLE_RHS"; return Info;
        }
    }
    const size_t Nn = B.size();
    X.assign(Nn, 0.0);
    std::vector<double> R = B, Z(Nn, 0.0), P(Nn, 0.0), Ap(Nn, 0.0);
    Precond(R, Z);
    P = Z;
    double RZ = 0; for (size_t I = 0; I < Nn; ++I) RZ += R[I] * Z[I];
    double BNorm = VecNorm(B);
    const double Target = Tol * std::max(1e-300, BNorm);
    bool bStopped = false;
    for (int It = 0; It < MaxIter; ++It)
    {
        Op.Apply(P, Ap);
        double PAP = 0; for (size_t I = 0; I < Nn; ++I) PAP += P[I] * Ap[I];
        if (std::fabs(PAP) < 1e-300) { Info.Reason = "CG_BREAKDOWN"; break; }
        const double Alpha = RZ / PAP;
        for (size_t I = 0; I < Nn; ++I) { X[I] += Alpha * P[I]; R[I] -= Alpha * Ap[I]; }
        ++Info.Iterations;
        if (Mut & SolMutFalseResidual)
        {
            if (It == 1) { Info.ReportedResidual = Target * 0.5; Info.TrueResidual = VecNorm(R) / std::max(1e-300, BNorm); Info.bOk = true; Info.Reason = "FALSE_RESIDUAL_MUTATION"; return Info; }
        }
        const double RN = VecNorm(R);
        Info.ReportedResidual = RN / std::max(1e-300, BNorm);
        if (RN <= Target) { bStopped = true; break; }
        Precond(R, Z);
        double RZNew = 0; for (size_t I = 0; I < Nn; ++I) RZNew += R[I] * Z[I];
        const double Beta = RZNew / std::max(1e-300, RZ);
        for (size_t I = 0; I < Nn; ++I) P[I] = Z[I] + Beta * P[I];
        RZ = RZNew;
    }
    std::vector<double> TrueR; double Rel = 0;
    ResidualOf(Op, X, B, TrueR, &Rel);
    Info.TrueResidual = Rel;
    if (!(Mut & SolMutFalseResidual)) Info.ReportedResidual = Rel;
    Info.bOk = Info.TrueResidual <= Tol;
    if (!Info.bOk && !bStopped) Info.Reason = Info.Reason.empty() ? "MAX_ITER" : Info.Reason;
    if (Mut & SolMutWrongNullspace)
    {
        for (double& V : X) V += 1.0; // MUTATION: wrong constant/nullspace handling
        Info.Reason = "WRONG_NULLSPACE_MUTATION";
    }
    return Info;
}

// Geometric multigrid V-cycle for constant-coefficient node-centered Dirichlet Poisson.
class MG2D
{
public:
    int N = 0;
    double InvH2 = 0.0;
    static void ZeroBoundary(int Nn, std::vector<double>& U) {}
    static double Dot(const std::vector<double>& A, const std::vector<double>& B) { double S = 0; for (size_t I = 0; I < A.size(); ++I) S += A[I] * B[I]; return S; }
    static void Smooth(int Nn, std::vector<double>& U, const std::vector<double>& B, int Sweeps, double Omega = 0.8)
    {
        const double InvH2 = static_cast<double>(Nn + 1) * (Nn + 1);
        const int NN = Nn * Nn;
        std::vector<double> AX(NN);
        for (int S = 0; S < Sweeps; ++S)
        {
            for (int Y = 0; Y < Nn; ++Y) for (int X = 0; X < Nn; ++X)
            {
                const int I = Y * Nn + X;
                double Sum = 0;
                if (X > 0) Sum += U[I - 1]; if (X + 1 < Nn) Sum += U[I + 1];
                if (Y > 0) Sum += U[I - Nn]; if (Y + 1 < Nn) Sum += U[I + Nn];
                AX[I] = (4.0 * U[I] - Sum) * InvH2;
            }
            for (int I = 0; I < NN; ++I) U[I] += Omega * (B[I] - AX[I]) / (4.0 * InvH2);
        }
    }
    static void Residual(int Nn, const std::vector<double>& U, const std::vector<double>& B, std::vector<double>& R)
    {
        const double InvH2 = static_cast<double>(Nn + 1) * (Nn + 1);
        R.assign(Nn * Nn, 0.0);
        for (int Y = 0; Y < Nn; ++Y) for (int X = 0; X < Nn; ++X)
        {
            const int I = Y * Nn + X;
            double Sum = 4.0 * U[I];
            if (X > 0) Sum -= U[I - 1]; if (X + 1 < Nn) Sum -= U[I + 1];
            if (Y > 0) Sum -= U[I - Nn]; if (Y + 1 < Nn) Sum -= U[I + Nn];
            R[I] = B[I] - Sum * InvH2;
        }
    }
    static void Restrict(int Nf, const std::vector<double>& Rf, std::vector<double>& Rc)
    {
        const int Nc = (Nf - 1) / 2;
        Rc.assign(Nc * Nc, 0.0);
        for (int Yc = 0; Yc < Nc; ++Yc) for (int Xc = 0; Xc < Nc; ++Xc)
        {
            const int Xf = 2 * Xc + 1, Yf = 2 * Yc + 1; // coarse nodes map to odd fine interior indices (N=2^k-1)
            double S = 0;
            // Full-weighting-like 3x3 around coarse node (u=0 outside).
            for (int dy = -1; dy <= 1; ++dy) for (int dx = -1; dx <= 1; ++dx)
            {
                const int X = Xf + dx, Y = Yf + dy;
                if (X < 0 || Y < 0 || X >= Nf || Y >= Nf) continue;
                const double W = (dx == 0 ? 2.0 : 1.0) * (dy == 0 ? 2.0 : 1.0);
                S += W * Rf[Y * Nf + X];
            }
            Rc[Yc * Nc + Xc] = S / 16.0;
        }
    }
    static void ProlongAdd(int Nc, const std::vector<double>& Ec, std::vector<double>& Uf)
    {
        const int Nf = Nc * 2 + 1;
        for (int Yf = 0; Yf < Nf; ++Yf) for (int Xf = 0; Xf < Nf; ++Xf)
        {
            // Bilinear prolongation between coarse nodes located at odd fine indices.
            const double Gy = (Yf - 1) * 0.5, Gx = (Xf - 1) * 0.5;
            const int Y0 = static_cast<int>(std::floor(Gy)), X0 = static_cast<int>(std::floor(Gx));
            const double Fy = Gy - Y0, Fx = Gx - X0;
            auto Sample = [&](int Xc, int Yc) -> double
            {
                if (Xc < 0 || Yc < 0 || Xc >= Nc || Yc >= Nc) return 0.0;
                return Ec[Yc * Nc + Xc];
            };
            double V = (1 - Fy) * ((1 - Fx) * Sample(X0, Y0) + Fx * Sample(X0 + 1, Y0)) +
                       Fy * ((1 - Fx) * Sample(X0, Y0 + 1) + Fx * Sample(X0 + 1, Y0 + 1));
            Uf[Yf * Nf + Xf] += V;
        }
    }
    static void VCycle(int Nn, std::vector<double>& U, const std::vector<double>& B, int Level)
    {
        if (Nn <= 1)
        {
            // 1x1 coarsest grid: exact diagonal solve with h=1/2 (diag 4*4=16)
            if (!B.empty()) U[0] = B[0] / 16.0;
            return;
        }
        Smooth(Nn, U, B, 2, 0.8);
        std::vector<double> R, Rc, Ec;
        Residual(Nn, U, B, R);
        Restrict(Nn, R, Rc);
        const int Nc = (Nn - 1) / 2;
        Ec.assign(Nc * Nc, 0.0);
        VCycle(Nc, Ec, Rc, Level + 1);
        ProlongAdd(Nc, Ec, U);
        Smooth(Nn, U, B, 2, 0.8);
    }
    static SolveInfo SolveMG(int Nn, const std::vector<double>& B, std::vector<double>& X, double Tol, int MaxCycle)
    {
        SolveInfo Info; X.assign(Nn * Nn, 0.0);
        std::vector<double> R;
        double Rel = 1.0;
        for (int C = 0; C < MaxCycle; ++C)
        {
            Residual(Nn, X, B, R);
            double RN = VecNorm(R), BN = VecNorm(B); Rel = RN / std::max(1e-300, BN);
            if (Rel <= Tol) { Info.bOk = true; Info.Iterations = C; Info.TrueResidual = Rel; Info.ReportedResidual = Rel; return Info; }
            VCycle(Nn, X, B, 0);
            ++Info.Iterations;
        }
        Residual(Nn, X, B, R); Rel = VecNorm(R) / std::max(1e-300, VecNorm(B));
        Info.TrueResidual = Info.ReportedResidual = Rel; Info.bOk = Rel <= Tol;
        return Info;
    }
};
}
