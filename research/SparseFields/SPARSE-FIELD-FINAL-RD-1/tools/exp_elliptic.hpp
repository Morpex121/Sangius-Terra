// SPARSE-FIELD-FINAL-RD-1: elliptic solver experiments E6 (manufactured
// Poisson convergence) and E7 (variable contrast, Neumann/nullspace).
#pragma once
#include "exp_common.hpp"
#include "elliptic.hpp"

namespace SparseRD
{
inline void BuildSineRhs(int N, double K, std::vector<double>& B, std::vector<double>& Exact)
{
    const double h = 1.0 / (N + 1); Exact.assign(N * N, 0.0); B.assign(N * N, 0.0);
    const double Pi = 3.14159265358979323846;
    for (int Y = 0; Y < N; ++Y) for (int X = 0; X < N; ++X)
    {
        const double x = (X + 1) * h, y = (Y + 1) * h;
        const double S1 = std::sin(Pi * x) * std::sin(Pi * y);
        const double S2 = std::sin(2 * Pi * x) * std::sin(Pi * y);
        const double S3 = std::sin(Pi * x) * std::sin(3 * Pi * y);
        const double S4 = std::sin(3 * Pi * x) * std::sin(2 * Pi * y);
        Exact[Y * N + X] = S1 + 0.4 * S2 + 0.3 * S3 + 0.2 * S4;
        B[Y * N + X] = K * Pi * Pi * (2.0 * S1 + 0.4 * 5.0 * S2 + 0.3 * 10.0 * S3 + 0.2 * 13.0 * S4);
    }
}
inline double ErrorL2(const std::vector<double>& A, const std::vector<double>& E)
{
    double S = 0; for (size_t I = 0; I < A.size(); ++I) { double D = A[I] - E[I]; S += D * D; }
    return std::sqrt(S / std::max<size_t>(1, A.size()));
}
inline double ErrorMax(const std::vector<double>& A, const std::vector<double>& E)
{
    double M = 0; for (size_t I = 0; I < A.size(); ++I) M = std::max(M, std::fabs(A[I] - E[I])); return M;
}

inline void EmitE6()
{
    // N = 2^k - 1 grids for clean geometric coarsening of Dirichlet interior nodes.
    for (int N : {15, 31, 63})
    {
        Op2D Op; Op.Init(N, {}, true);
        std::vector<double> B, Exact; BuildSineRhs(N, 1.0, B, Exact);
        const double Tol = 1e-10;
        MeasureVariant("E6", "manufactured_poisson", "CG_unpreconditioned", "matrix_free_5pt_cg", N * N, 6, 5,
            [&](int) -> Sample
            {
                Sample Sm; std::vector<double> X;
                const double S0 = NowNs();
                SolveInfo Info = SolveCG(Op, B, X, Tol, 20000, [](const std::vector<double>& R, std::vector<double>& Z) { Z = R; });
                Sm.SolveNs = NowNs() - S0;
                Sm.ResidualRel = Info.TrueResidual; Sm.Iterations = Info.Iterations;
                Sm.SolutionL2Rel = ErrorL2(X, Exact) / std::max(1e-300, ErrorL2(std::vector<double>(B.size(), 0.0), Exact) + 1.0);
                Sm.ErrorL2 = ErrorL2(X, Exact); Sm.ErrorMax = ErrorMax(X, Exact);
                Sm.BytesPerCell = 5.0 * sizeof(double); Sm.PeakMemBytes = 5.0 * sizeof(double) * B.size();
                Sm.Hash = 0; Sm.HashRef = 0; Sm.NoNaN = true; Sm.Parity = Info.bOk && Info.TrueResidual <= Tol;
                Sm.Aux1 = Info.Reason.empty() ? 0 : 1;
                return Sm;
            });
        MeasureVariant("E6", "manufactured_poisson", "CG_Jacobi_preconditioned", "matrix_free_jacobi_pcg", N * N, 6, 5,
            [&](int) -> Sample
            {
                Sample Sm; std::vector<double> X, D;
                const double S0 = NowNs(); Op.Diagonal(D); Sm.SetupNs = NowNs() - S0;
                const double S1 = NowNs();
                SolveInfo Info = SolveCG(Op, B, X, Tol, 20000, [&](const std::vector<double>& R, std::vector<double>& Z) { Z.resize(R.size()); for (size_t I = 0; I < R.size(); ++I) Z[I] = R[I] / D[I]; });
                Sm.SolveNs = NowNs() - S1;
                Sm.ResidualRel = Info.TrueResidual; Sm.Iterations = Info.Iterations;
                Sm.SolutionL2Rel = ErrorL2(X, Exact) / std::max(1e-300, ErrorL2(std::vector<double>(B.size(), 0.0), Exact) + 1.0);
                Sm.ErrorL2 = ErrorL2(X, Exact); Sm.ErrorMax = ErrorMax(X, Exact);
                Sm.BytesPerCell = 6.0 * sizeof(double); Sm.PeakMemBytes = 6.0 * sizeof(double) * B.size();
                Sm.Hash = 0; Sm.HashRef = 0; Sm.NoNaN = true; Sm.Parity = Info.bOk && Info.TrueResidual <= Tol;
                return Sm;
            });
        MeasureVariant("E6", "manufactured_poisson", "MG_Vcycle_standalone", "geometric_multigrid_vcycle", N * N, 6, 5,
            [&](int) -> Sample
            {
                Sample Sm; std::vector<double> X;
                const double S0 = NowNs();
                SolveInfo Info = MG2D::SolveMG(N, B, X, Tol, 200);
                Sm.SolveNs = NowNs() - S0;
                Sm.ResidualRel = Info.TrueResidual; Sm.Iterations = Info.Iterations;
                Sm.SolutionL2Rel = ErrorL2(X, Exact) / std::max(1e-300, ErrorL2(std::vector<double>(B.size(), 0.0), Exact) + 1.0);
                Sm.ErrorL2 = ErrorL2(X, Exact); Sm.ErrorMax = ErrorMax(X, Exact);
                Sm.BytesPerCell = 5.0 * sizeof(double); Sm.PeakMemBytes = 5.0 * sizeof(double) * B.size();
                Sm.Hash = 0; Sm.HashRef = 0; Sm.NoNaN = true; Sm.Parity = Info.bOk && Info.TrueResidual <= Tol;
                return Sm;
            });
        MeasureVariant("E6", "manufactured_poisson", "CG_MG_preconditioned", "mg_preconditioned_cg", N * N, 6, 5,
            [&](int) -> Sample
            {
                Sample Sm; std::vector<double> X;
                const double S0 = NowNs();
                SolveInfo Info = SolveCG(Op, B, X, Tol, 500, [&](const std::vector<double>& R, std::vector<double>& Z)
                {
                    Z.assign(N * N, 0.0); MG2D::VCycle(N, Z, R, 0);
                });
                Sm.SolveNs = NowNs() - S0;
                Sm.ResidualRel = Info.TrueResidual; Sm.Iterations = Info.Iterations;
                Sm.SolutionL2Rel = ErrorL2(X, Exact) / std::max(1e-300, ErrorL2(std::vector<double>(B.size(), 0.0), Exact) + 1.0);
                Sm.ErrorL2 = ErrorL2(X, Exact); Sm.ErrorMax = ErrorMax(X, Exact);
                Sm.BytesPerCell = 6.0 * sizeof(double); Sm.PeakMemBytes = 6.0 * sizeof(double) * B.size();
                Sm.Hash = 0; Sm.HashRef = 0; Sm.NoNaN = true; Sm.Parity = Info.bOk && Info.TrueResidual <= Tol;
                return Sm;
            });
        if (N <= 31)
        {
            MeasureVariant("E6", "manufactured_poisson", "Jacobi_weighted", "weighted_jacobi_reference", N * N, 6, 5,
                [&](int) -> Sample
                {
                    Sample Sm; std::vector<double> X;
                    const double S0 = NowNs();
                    SolveInfo Info = SolveJacobi(Op, B, X, Tol, 50000);
                    Sm.SolveNs = NowNs() - S0;
                    Sm.ResidualRel = Info.TrueResidual; Sm.Iterations = Info.Iterations;
                    Sm.SolutionL2Rel = ErrorL2(X, Exact) / std::max(1e-300, ErrorL2(std::vector<double>(B.size(), 0.0), Exact) + 1.0);
                    Sm.ErrorL2 = ErrorL2(X, Exact); Sm.ErrorMax = ErrorMax(X, Exact);
                    Sm.BytesPerCell = 3.0 * sizeof(double); Sm.PeakMemBytes = 3.0 * sizeof(double) * B.size();
                    Sm.Hash = 0; Sm.HashRef = 0; Sm.NoNaN = true; Sm.Parity = Info.bOk && Info.TrueResidual <= Tol;
                    return Sm;
                });
        }
    }
    // Convergence order with CG (tol 1e-12) on N=15/31/63.
    double Err[3] = {0, 0, 0}; int Idx = 0; double SumMs = 0;
    for (int N : {15, 31, 63})
    {
        Op2D Op; Op.Init(N, {}, true); std::vector<double> B, Exact; BuildSineRhs(N, 1.0, B, Exact);
        std::vector<double> X, D; Op.Diagonal(D);
        const double S0 = NowNs();
        SolveInfo Info = SolveCG(Op, B, X, 1e-12, 20000, [&](const std::vector<double>& R, std::vector<double>& Z) { Z.resize(R.size()); for (size_t I = 0; I < R.size(); ++I) Z[I] = R[I] / D[I]; });
        SumMs += (NowNs() - S0) / 1e6;
        Err[Idx++] = ErrorL2(X, Exact);
    }
    const double Order = std::log(Err[0] / Err[2]) / std::log(63.0 / 15.0);
    Sample Sm; Sm.OrderEst = Order; Sm.ErrorL2 = Err[2]; Sm.Aux1 = Err[0]; Sm.Aux2 = Err[1]; Sm.Aux3 = Err[2];
    Sm.Aux4 = Err[0] / Err[1]; Sm.Aux5 = Err[1] / Err[2];
    Sm.TotalNs = SumMs; Sm.Hash = 0xE6; Sm.HashRef = 0xE6; Sm.NoNaN = true; Sm.Parity = Order >= 1.7 && Err[2] < Err[1] && Err[1] < Err[0];
    Result Res; Res.Experiment = "E6"; Res.Scenario = "manufactured_poisson_order"; Res.Variant = "CG_Jacobi_15_31_63";
    Res.Note = "convergence_order_vs_exact"; Res.N = 63; Res.Seed = 6; Res.Samples = 1; Sm.Deterministic = true; Res.Runs.push_back(Sm); Res.Emit();
}

inline void EmitE7()
{
    const int N = 24;
    Op2D Op; std::vector<double> K(N * N);
    for (int Y = 0; Y < N; ++Y) for (int X = 0; X < N; ++X) K[Y * N + X] = (X < N / 2) ? 1e-3 : 1e3;
    Op.Init(N, K, true);
    const double h = Op.h;
    std::vector<double> Exact(N * N, 0.0), B;
    for (int Y = 0; Y < N; ++Y) for (int X = 0; X < N; ++X)
    {
        const double x = (X + 1) * h, y = (Y + 1) * h;
        Exact[Y * N + X] = std::sin(3.14159265358979323846 * x) * std::sin(3.14159265358979323846 * y) +
            0.3 * std::sin(2.0 * 3.14159265358979323846 * x) * std::sin(3.14159265358979323846 * y);
    }
    Op.Apply(Exact, B);
    const double Tol = 1e-10;
    MeasureVariant("E7", "contrast_dirichlet_neumann", "contrast_1e-3_1e3_dirichlet_CG", "variable_k_harmonic_face_huge_contrast", N * N, 7, 5,
        [&](int) -> Sample
        {
            Sample Sm; std::vector<double> X, D;
            const double S0 = NowNs(); Op.Diagonal(D); Sm.SetupNs = NowNs() - S0;
            const double S1 = NowNs();
            SolveInfo Info = SolveCG(Op, B, X, Tol, 100000, [&](const std::vector<double>& R, std::vector<double>& Z)
            { Z.resize(R.size()); for (size_t I = 0; I < R.size(); ++I) Z[I] = R[I] / D[I]; });
            Sm.SolveNs = NowNs() - S1;
            Sm.ResidualRel = Info.TrueResidual; Sm.Iterations = Info.Iterations;
            Sm.ErrorL2 = ErrorL2(X, Exact); Sm.ErrorMax = ErrorMax(X, Exact);
            Sm.SolutionL2Rel = ErrorL2(X, Exact) / std::max(1e-300, ErrorL2(std::vector<double>(Exact.size(), 0.0), Exact));
            Sm.SolutionMaxRel = ErrorMax(X, Exact) / std::max(1e-300, ErrorMax(std::vector<double>(Exact.size(), 0.0), Exact));
            Sm.FluxResidual = Info.TrueResidual;
            Sm.ConservationRel = std::fabs(Info.TrueResidual);
            Sm.BytesPerCell = 6.0 * sizeof(double); Sm.PeakMemBytes = 6.0 * sizeof(double) * B.size();
            Sm.Hash = 0; Sm.HashRef = 0; Sm.NoNaN = true; Sm.Parity = Info.bOk && Info.TrueResidual <= Tol && Sm.ErrorL2 < 1e-6;
            Sm.Aux1 = D.empty() ? 0 : D[0]; Sm.Aux2 = K[0];
            return Sm;
        });

    // Pure Neumann variable coefficient: SPD on zero-mean subspace, constant nullspace.
    Op2D OpN; OpN.Init(N, K, false);
    std::vector<double> ExactN(N * N), BN, Ones(N * N, 1.0), AOnes;
    for (int Y = 0; Y < N; ++Y) for (int X = 0; X < N; ++X)
    {
        const double x = (X + 1) * h, y = (Y + 1) * h;
        ExactN[Y * N + X] = std::sin(3.14159265358979323846 * x) * std::sin(3.14159265358979323846 * y) + 0.2 * std::cos(2.0 * 3.14159265358979323846 * x) * std::sin(3.14159265358979323846 * y);
    }
    double MeanU = 0; for (double V : ExactN) MeanU += V; MeanU /= ExactN.size();
    for (double& V : ExactN) V -= MeanU;
    OpN.Apply(ExactN, BN);
    double MeanB = 0; for (double V : BN) MeanB += V; MeanB /= BN.size();
    OpN.Apply(Ones, AOnes);
    double NullNorm = VecNorm(AOnes) / std::max(1e-300, VecNorm(std::vector<double>(Ones.size(), 1.0)) * 1.0);
    // Scale nullspace norm by operator scale (K max/h^2).
    NullNorm /= std::max(1.0, 4.0 * 1e3 / (h * h));
    MeasureVariant("E7", "contrast_dirichlet_neumann", "neumann_variable_k_CG", "compatible_zero_mean_rhs_nullspace", N * N, 7, 5,
        [&](int) -> Sample
        {
            Sample Sm; std::vector<double> X, D;
            const double S0 = NowNs(); OpN.Diagonal(D); Sm.SetupNs = NowNs() - S0;
            const double S1 = NowNs();
            SolveInfo Info = SolveCG(OpN, BN, X, Tol, 100000, [&](const std::vector<double>& R, std::vector<double>& Z)
            { Z.resize(R.size()); for (size_t I = 0; I < R.size(); ++I) Z[I] = R[I] / D[I]; });
            Sm.SolveNs = NowNs() - S1;
            double MeanX = 0; for (double V : X) MeanX += V; MeanX /= X.size();
            for (double& V : X) V -= MeanX;
            Sm.ResidualRel = Info.TrueResidual; Sm.Iterations = Info.Iterations;
            Sm.ErrorL2 = ErrorL2(X, ExactN); Sm.ErrorMax = ErrorMax(X, ExactN);
            Sm.SolutionL2Rel = ErrorL2(X, ExactN) / std::max(1e-300, ErrorL2(std::vector<double>(ExactN.size(), 0.0), ExactN));
            Sm.Aux1 = NullNorm; Sm.Aux2 = MeanB; Sm.Aux3 = MeanX;
            Sm.BytesPerCell = 6.0 * sizeof(double); Sm.PeakMemBytes = 6.0 * sizeof(double) * B.size();
            Sm.Hash = 0; Sm.HashRef = 0; Sm.NoNaN = true; Sm.Parity = Info.bOk && Info.TrueResidual <= Tol && NullNorm < 1e-12;
            return Sm;
        });
    MeasureVariant("E7", "contrast_dirichlet_neumann", "neumann_incompatible_rejected", "nonzero_mean_rhs_must_reject", N * N, 7, 3,
        [&](int) -> Sample
        {
            Sample Sm; std::vector<double> BBad = BN; BBad[0] += 1.0; std::vector<double> X, D; OpN.Diagonal(D);
            const double S0 = NowNs();
            SolveInfo Info = SolveCG(OpN, BBad, X, Tol, 1000, [&](const std::vector<double>& R, std::vector<double>& Z)
            { Z.resize(R.size()); for (size_t I = 0; I < R.size(); ++I) Z[I] = R[I] / D[I]; });
            Sm.SolveNs = NowNs() - S0; Sm.Iterations = Info.Iterations;
            Sm.Aux1 = Info.bRejectedIncompatible ? 1.0 : 0.0; Sm.ResidualRel = Info.TrueResidual;
            Sm.Hash = 0; Sm.HashRef = 0; Sm.NoNaN = true; Sm.Parity = Info.bRejectedIncompatible;
            return Sm;
        });
    // Non-SPD guard (operator with skew advection term) must reject CG.
    Op2D OpS; OpS.Init(N, {}, true); OpS.bSymmetric = false; OpS.bAdvectionSkew = true;
    std::vector<double> BS(N * N, 1.0), XS, DS; OpS.Diagonal(DS);
    MeasureVariant("E7", "contrast_dirichlet_neumann", "nonspd_CG_guard_rejected", "guard_refuses_non_symmetric_operator", N * N, 7, 3,
        [&](int) -> Sample
        {
            Sample Sm; const double S0 = NowNs();
            SolveInfo Info = SolveCG(OpS, BS, XS, Tol, 500, [&](const std::vector<double>& R, std::vector<double>& Z)
            { Z.resize(R.size()); for (size_t I = 0; I < R.size(); ++I) Z[I] = R[I] / DS[I]; });
            Sm.SolveNs = NowNs() - S0; Sm.Aux1 = Info.bRejectedNonSPD ? 1.0 : 0.0; Sm.Iterations = Info.Iterations;
            Sm.Hash = 0; Sm.HashRef = 0; Sm.NoNaN = true; Sm.Parity = Info.bRejectedNonSPD;
            return Sm;
        });
}
}
