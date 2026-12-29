// ADAPTIVE-TIME-CROSS-SYSTEM-RD-1: 1-D advection-diffusion + first-order
// reaction A->B with exact exponential local reaction (positivity guaranteed),
// immobile product B (no B flux, stoichiometry A+B conserved locally), and
// reaction-enthalpy ledger. Surrogate for MaterialContactReactions/enthalpy.
#pragma once
#include "grid_stepper.hpp"

namespace AdaptiveTimeRD
{
struct ReactionParams
{
    int N = 128;
    double Dx = 0.02;       // m
    double Velocity = 1.0;  // m/s (+x)
    double Diffusion = 0.005; // m^2/s
    double RateK = 8.0;     // 1/s
    double HeatJPerMol = 1.0e5;
    double WakeAThreshold = 1e-12;
};

class ReactionModel
{
public:
    ReactionParams P;
    GridStepper Grid;
    double ReactionHeatJ = 0.0;
    double RateIntegral = 0.0;

    void Init(const ReactionParams& InP, const std::vector<double>& A, const std::vector<double>& B, double InDtBase)
    {
        P = InP;
        Grid.Init(P.N, 3, P.Dx, InDtBase, false);
        for (int C = 0; C < P.N; ++C)
        {
            Grid.U[0][C] = A[C] * P.Dx;
            Grid.U[1][C] = B[C] * P.Dx;
            Grid.U[2][C] = 0.0;
        }
        ReactionHeatJ = 0.0; RateIntegral = 0.0;
    }
    void Flux(int C, const FieldArray& U, double Out[4])
    {
        const int R = (C + 1 == P.N) ? 0 : C + 1;
        const double AL = U[0][C] / P.Dx, AR = U[0][R] / P.Dx;
        const double Up = (P.Velocity >= 0.0) ? AL : AR;
        Out[0] = P.Velocity * Up - P.Diffusion * (AR - AL) / P.Dx;
        Out[1] = 0.0; // B immobile product
        Out[2] = 0.0; // reaction enthalpy stored, not conducted
        Out[3] = 0.0;
    }
    void Source(int C, double DtCell, FieldArray& U)
    {
        const double A = U[0][C];
        if (A > 0.0 && DtCell > 0.0 && P.RateK > 0.0)
        {
            double Decay = A * (1.0 - std::exp(-P.RateK * DtCell));
            if (Decay < 0.0) Decay = 0.0;
            if (Decay > A) Decay = A;
            U[0][C] -= Decay;
            U[1][C] += Decay;
            const double Heat = Decay * P.HeatJPerMol;
            U[2][C] += Heat;
            ReactionHeatJ += Heat;
        }
        RateIntegral += DtCell;
    }
    void AdvanceTick()
    {
        Grid.AdvanceTick(
            [this](int C, const FieldArray& U, double Out[4]) { Flux(C, U, Out); },
            [this](int C, double DtCell, FieldArray& U) { Source(C, DtCell, U); },
            [this](int C, const FieldArray& Pending, const FieldArray&)
            {
                return std::fabs(Pending[0][C]) > P.WakeAThreshold;
            });
    }
    double TotalA() const { return Grid.TotalFieldActive(0) + Grid.TotalField(0) - Grid.TotalFieldActive(0) * 0; }
    double SumAWithPending() const { return Grid.TotalField(0); }
    double SumB() const { return Grid.TotalField(1); }
    double SumA() const { return Grid.TotalField(0); }
    double SumEnergy() const
    {
        double S = 0;
        for (int C = 0; C < P.N; ++C) S += Grid.U[2][C] + Grid.Pending[2][C];
        return S;
    }
    double MinA() const
    {
        double M = 1e300;
        for (int C = 0; C < P.N; ++C) M = std::min(M, Grid.U[0][C] / P.Dx);
        return M;
    }
    double MinB() const
    {
        double M = 1e300;
        for (int C = 0; C < P.N; ++C) M = std::min(M, Grid.U[1][C] / P.Dx);
        return M;
    }
    double FrontPosition() const
    {
        // Half-maximum of accumulated reaction product B.
        double MaxB = 0;
        for (int C = 0; C < P.N; ++C) MaxB = std::max(MaxB, Grid.U[1][C] / P.Dx);
        if (MaxB <= 1e-15) return 0.0;
        for (int C = 0; C < P.N; ++C)
            if (Grid.U[1][C] / P.Dx >= 0.5 * MaxB) return (C + 0.5) * P.Dx;
        return P.N * P.Dx;
    }
    std::vector<double> FieldA() const
    {
        std::vector<double> R(P.N);
        for (int C = 0; C < P.N; ++C) R[C] = Grid.U[0][C] / P.Dx;
        return R;
    }
    std::vector<double> FieldB() const
    {
        std::vector<double> R(P.N);
        for (int C = 0; C < P.N; ++C) R[C] = Grid.U[1][C] / P.Dx;
        return R;
    }
    double L2Error(const std::vector<double>& RefA, const std::vector<double>& RefB) const
    {
        double S = 0;
        for (int C = 0; C < P.N; ++C)
        {
            const double DA = Grid.U[0][C] / P.Dx - RefA[C];
            const double DB = Grid.U[1][C] / P.Dx - RefB[C];
            S += DA * DA + DB * DB;
        }
        return std::sqrt(S / std::max(1, P.N));
    }
    bool HasNonFinite() const
    {
        for (int C = 0; C < P.N; ++C)
            for (int F = 0; F < 3; ++F)
                if (!IsFinite(Grid.U[F][C]) || !IsFinite(Grid.Pending[F][C])) return true;
        return false;
    }
    StateHash HashState() const { return Grid.HashState(); }
};
}
