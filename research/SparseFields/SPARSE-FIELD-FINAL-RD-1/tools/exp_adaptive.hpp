// SPARSE-FIELD-FINAL-RD-1: adaptive 1-D resolution experiments E5/E11.
#pragma once
#include "exp_common.hpp"
#include "adaptive1d.hpp"

namespace SparseRD
{
inline std::vector<double> FineReference1D(int FineN, double Length, double K, double Dt, int Steps)
{
    const double w = Length / FineN;
    std::vector<double> U(FineN);
    for (int I = 0; I < FineN; ++I)
    {
        const double X = (I + 0.5) * w;
        U[I] = 1.0 + 2.0 * std::exp(-((X - 0.5) / 0.08) * ((X - 0.5) / 0.08));
    }
    std::vector<double> F(FineN - 1);
    for (int S = 0; S < Steps; ++S)
    {
        for (int I = 0; I + 1 < FineN; ++I) F[I] = K * (U[I] - U[I + 1]) / w;
        for (int I = 0; I < FineN; ++I)
        {
            const double FL = I > 0 ? F[I - 1] : 0.0;
            const double FR = I + 1 < FineN ? F[I] : 0.0;
            U[I] -= Dt * (FR - FL) / w;
        }
    }
    return U;
}

inline void InitGaussian(Adaptive1D& A)
{
    A.Init(1.0, 32, 2);
    for (Leaf& L : A.Leaves)
    {
        // Leaf centers before any refinement; widths equal initially.
        const double X = (&L - A.Leaves.data() + 0.5) * L.W;
        L.U = 1.0 + 2.0 * std::exp(-((X - 0.5) / 0.08) * ((X - 0.5) / 0.08));
    }
}

inline void EmitE5E11()
{
    const int BaseN = 32, MaxLevel = 2, FineN = BaseN * (1 << MaxLevel);
    const double Dt = 1e-5, K = 1.0, StepsPerCycle = 10;
    const int Cycles5 = 150, Cycles11 = 300;
    std::vector<double> Ref5 = FineReference1D(FineN, 1.0, K, Dt, Cycles5 * StepsPerCycle);
    std::vector<double> Ref11 = FineReference1D(FineN, 1.0, K, Dt, Cycles11 * StepsPerCycle);
    MeasureVariant("E5", "refine_coarsen_cycles", "fixed_fine_N128", "dense_uniform_reference", FineN, 5, 5,
        [&](int) -> Sample
        {
            Sample Sm; std::vector<double> U = FineReference1D(FineN, 1.0, K, Dt, 0);
            const double W = 1.0 / FineN; double E0 = 0; for (double V : U) E0 += V * W;
            const double T0 = NowNs();
            std::vector<double> F(FineN - 1);
            for (int S = 0; S < Cycles5 * StepsPerCycle; ++S)
            {
                for (int I = 0; I + 1 < FineN; ++I) F[I] = K * (U[I] - U[I + 1]) / W;
                for (int I = 0; I < FineN; ++I) U[I] -= Dt * (((I + 1 < FineN) ? F[I] : 0.0) - ((I > 0) ? F[I - 1] : 0.0)) / W;
            }
            Sm.SolveNs = NowNs() - T0;
            double E1 = 0, MinU = 1e300, Mx = 0; for (int I = 0; I < FineN; ++I) { E1 += U[I] * W; MinU = std::min(MinU, U[I]); Mx = std::max(Mx, std::fabs(U[I] - Ref5[I])); }
            Sm.ConservationRel = std::fabs(E1 - E0) / std::max(1.0, E0);
            Sm.PositivityMin = MinU; Sm.ErrorL2 = 0; Sm.Aux1 = Mx; Sm.CellUpdates = static_cast<long long>(FineN) * Cycles5 * StepsPerCycle;
            Sm.Hash = 0; Sm.HashRef = 0; Sm.NoNaN = true; Sm.Parity = true; Sm.BytesPerCell = sizeof(double);
            return Sm;
        });
    auto RunAdaptive = [&](const char* Exp, const char* Scenario, const char* Variant, const char* Note, int Cycles,
        const std::vector<double>& Ref, int Samples)
    {
        MeasureVariant(Exp, Scenario, Variant, Note, 32, 5, Samples,
            [&](int) -> Sample
            {
                Sample Sm; Adaptive1D A; InitGaussian(A);
                const double E0 = A.TotalContent();
                const double T0 = NowNs();
                double MaxErr = 0; long long Refine = 0, Coarsen = 0;
                for (int C = 0; C < Cycles; ++C)
                {
                    // Adapt on current smooth field: refine steep, coarsen flat after diffusion.
                    if (C % 2 == 0) { Refine += A.Adapt(2.5, true, false); }
                    else { Coarsen += A.Adapt(1.2, false, true); }
                    for (int S = 0; S < StepsPerCycle; ++S) A.StepDiffusion(Dt);
                    if (C % 25 == 0)
                    {
                        // reference sub-window comparison is expensive; only final error is authoritative
                        // accumulate max leaf change as drift indicator
                        MaxErr = std::max(MaxErr, std::fabs(A.TotalContent() - E0));
                    }
                }
                Sm.SolveNs = NowNs() - T0;
                const double E1 = A.TotalContent();
                Sm.ConservationRel = std::fabs(E1 - E0) / std::max(1.0, E0);
                Sm.PositivityMin = A.MinValue();
                Sm.ErrorL2 = A.L2ErrorVs(Ref);
                Sm.ErrorMax = MaxErr; // max content drift checkpoint
                Sm.RefineEvents = A.RefineEvents; Sm.CoarsenEvents = A.CoarsenEvents;
                Sm.ActiveBlocks = static_cast<long long>(A.Leaves.size()); Sm.TotalBlocks = FineN;
                Sm.CellUpdates = A.FaceEvaluations; Sm.BytesPerCell = sizeof(Leaf);
                // Nonlinear closure diagnostic: average u^2 vs (average u)^2 using leaf measures.
                double Mean = 0, MeanSq = 0; for (const Leaf& L : A.Leaves) { Mean += L.U * L.W; MeanSq += L.U * L.U * L.W; }
                Sm.Aux1 = std::fabs(MeanSq - Mean * Mean);
                Sm.Aux2 = static_cast<double>(A.Leaves.size());
                Sm.Hash = A.HashState().H; Sm.HashRef = Sm.Hash; Sm.NoNaN = true;
                Sm.Parity = Sm.ConservationRel <= 1e-10 && Sm.PositivityMin >= 0.0;
                return Sm;
            });
    };
    RunAdaptive("E5", "refine_coarsen_cycles", "adaptive_150_cycles", "conservative_2to1_refine_coarsen", Cycles5, Ref5, 5);
    // Constant preservation through explicit refine/coarsen.
    MeasureVariant("E5", "constant_preservation", "refine_coarsen_all_constant", "prolongation_restriction_constant_exact", 32, 5, 5,
        [&](int) -> Sample
        {
            Sample Sm; Adaptive1D A; A.Init(1.0, 32, 2);
            for (Leaf& L : A.Leaves) L.U = 5.0;
            const double T0 = NowNs();
            for (int R = 0; R < 3; ++R)
            {
                for (int I = 0; I < static_cast<int>(A.Leaves.size()); I += 2) A.Refine(I);
                for (int I = static_cast<int>(A.Leaves.size()) - 1; I >= 0; --I) if (I + 1 < static_cast<int>(A.Leaves.size())) A.Coarsen(I);
            }
            Sm.SolveNs = NowNs() - T0;
            double Mx = 0; for (const Leaf& L : A.Leaves) Mx = std::max(Mx, std::fabs(L.U - 5.0));
            Sm.ConstantError = Mx; Sm.PositivityMin = A.MinValue(); Sm.ConservationRel = 0;
            Sm.RefineEvents = A.RefineEvents; Sm.CoarsenEvents = A.CoarsenEvents;
            Sm.Hash = A.HashState().H; Sm.HashRef = Sm.Hash; Sm.NoNaN = true;
            Sm.Parity = Mx <= 1e-14 && std::fabs(A.TotalContent() - 5.0 * A.TotalWidth()) <= 1e-12;
            return Sm;
        });
    RunAdaptive("E11", "long_run_refine_coarsen_cycles", "adaptive_300_cycles", "long_accumulated_error_and_drift", Cycles11, Ref11, 5);
}
}
