// ADAPTIVE-TIME-CROSS-SYSTEM-RD-1: 1-D periodic conservative linear-acoustics
// surrogate for the WaterSph motion/CFL/wake contract. First-order Rusanov
// flux: linear invariants (mean pressure, mean momentum) are conserved exactly
// by construction; quadratic acoustic energy is dissipative, reported honestly.
#pragma once
#include "grid_stepper.hpp"

namespace AdaptiveTimeRD
{
struct WaveParams
{
    int N = 128;
    double Dx = 0.1;        // m
    double Rho = 1000.0;    // kg/m^3
    double K = 1.0e7;       // Pa -> c = 100 m/s
    double WakePressureContent = 1.0e-6; // |pending p*dx| threshold
    double WakeMomentumContent = 1.0e-6;
};
// Content variables stored in GridStepper: U0 = p*dx [Pa*m], U1 = q*dx [kg/(m^2 s)*m]
class WaveModel
{
public:
    WaveParams P;
    GridStepper Grid;

    double SoundSpeed() const { return std::sqrt(P.K / P.Rho); }
    double CellEnergy(const FieldArray& U, int C) const
    {
        const double PPa = U[0][C] / P.Dx;
        const double Q = U[1][C] / P.Dx;
        return (0.5 * PPa * PPa / P.K + 0.5 * Q * Q / P.Rho) * P.Dx;
    }
    void Init(const WaveParams& InP, const std::vector<double>& Pressure, const std::vector<double>& Momentum, double InDtBase)
    {
        P = InP;
        Grid.Init(P.N, 2, P.Dx, InDtBase, true);
        for (int C = 0; C < P.N; ++C)
        {
            Grid.U[0][C] = Pressure[C] * P.Dx;
            Grid.U[1][C] = Momentum[C] * P.Dx;
        }
    }
    void Flux(int C, const FieldArray& U, double Out[4])
    {
        const int R = (C + 1 == P.N) ? 0 : C + 1;
        const double pL = U[0][C] / P.Dx, pR = U[0][R] / P.Dx;
        const double qL = U[1][C] / P.Dx, qR = U[1][R] / P.Dx;
        const double C0 = SoundSpeed();
        const double F0L = P.K * qL / P.Rho, F0R = P.K * qR / P.Rho;
        const double F1L = pL, F1R = pR;
        Out[0] = 0.5 * (F0L + F0R) - 0.5 * C0 * (pR - pL);
        Out[1] = 0.5 * (F1L + F1R) - 0.5 * C0 * (qR - qL);
        Out[2] = Out[3] = 0.0;
    }
    void AdvanceTick()
    {
        Grid.AdvanceTick(
            [this](int C, const FieldArray& U, double Out[4]) { Flux(C, U, Out); },
            [](int, double, FieldArray&) {},
            [this](int C, const FieldArray& Pending, const FieldArray&)
            {
                return std::fabs(Pending[0][C]) > P.WakePressureContent ||
                       std::fabs(Pending[1][C]) > P.WakeMomentumContent;
            });
    }
    double Pressure(int C) const { return Grid.U[0][C] / P.Dx; }
    double Momentum(int C) const { return Grid.U[1][C] / P.Dx; }
    double TotalPressureContent() const { return Grid.TotalField(0); }
    double TotalMomentumContent() const { return Grid.TotalField(1); }
    double TotalEnergy() const
    {
        double S = 0;
        for (int C = 0; C < P.N; ++C)
        {
            FieldArray Eff;
            Eff[0].assign(1, Grid.U[0][C] + Grid.Pending[0][C]);
            Eff[1].assign(1, Grid.U[1][C] + Grid.Pending[1][C]);
            S += CellEnergy(Eff, 0);
        }
        return S;
    }
    std::vector<double> Pressures() const
    {
        std::vector<double> R(P.N);
        for (int C = 0; C < P.N; ++C) R[C] = Pressure(C);
        return R;
    }
    double L2PressureError(const std::vector<double>& Ref) const
    {
        double S = 0;
        for (int C = 0; C < P.N; ++C) { const double D = Pressure(C) - Ref[C]; S += D * D; }
        return std::sqrt(S / std::max(1, P.N));
    }
    double MaxAbsPressure() const
    {
        double M = 0;
        for (int C = 0; C < P.N; ++C) M = std::max(M, std::fabs(Pressure(C)));
        return M;
    }
    bool HasNonFinite() const
    {
        for (int C = 0; C < P.N; ++C)
            for (int F = 0; F < 2; ++F)
                if (!IsFinite(Grid.U[F][C]) || !IsFinite(Grid.Pending[F][C])) return true;
        return false;
    }
    StateHash HashState() const { return Grid.HashState(); }
};
}
