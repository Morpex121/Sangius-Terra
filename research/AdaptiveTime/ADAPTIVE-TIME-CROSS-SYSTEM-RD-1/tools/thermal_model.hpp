// ADAPTIVE-TIME-CROSS-SYSTEM-RD-1: 1-D conservative finite-volume heat /
// enthalpy-phase model on top of GridStepper. Surrogate of the production
// contact-graph conduction + enthalpy phase model (not a UE/Chaos replacement).
#pragma once
#include "grid_stepper.hpp"

namespace AdaptiveTimeRD
{
struct ThermalParams
{
    int N = 64;
    double Dx = 0.01;       // m
    double Area = 1.0;      // m^2
    double Rho = 1000.0;    // kg/m^3
    double Cp = 1000.0;     // J/(kg K) single phase
    double K = 100.0;       // W/(m K)
    bool bPhase = false;
    double Tm = 273.15;     // K
    double Latent = 350016.0; // J/kg (catalog Water latent_fusion)
    double CpSolid = 2090.0;
    double CpLiquid = 4217.0;
    double WakeEnergyJ = 1.0e-3; // pending-energy threshold for physical wake
};

class ThermalModel
{
public:
    ThermalParams P;
    GridStepper Grid;

    double CellMass() const { return P.Rho * P.Area * P.Dx; }

    // Specific enthalpy relative to 0 K (J/kg). Single-phase: cp*T.
    double SpecificEnthalpy(double T) const
    {
        if (!P.bPhase) return P.Cp * T;
        const double Hm = P.CpSolid * P.Tm;
        if (T <= P.Tm) return P.CpSolid * T;
        return Hm + P.Latent + P.CpLiquid * (T - P.Tm);
    }
    double EnthalpyOfT(double T) const { return CellMass() * SpecificEnthalpy(T); }
    double TempFromEnthalpy(double H) const
    {
        const double Mass = CellMass();
        if (!P.bPhase) return H / (Mass * P.Cp);
        const double h = H / Mass;
        const double Hm = P.CpSolid * P.Tm;
        if (h <= Hm) return h / P.CpSolid;
        if (h < Hm + P.Latent) return P.Tm;
        return P.Tm + (h - Hm - P.Latent) / P.CpLiquid;
    }
    double LiquidFractionFromEnthalpy(double H) const
    {
        if (!P.bPhase) return 0.0;
        const double h = H / CellMass();
        const double Hm = P.CpSolid * P.Tm;
        if (h <= Hm) return 0.0;
        if (h >= Hm + P.Latent) return 1.0;
        return (h - Hm) / P.Latent;
    }
    double TempOfCell(int C) const { return TempFromEnthalpy(Grid.U[0][C]); }
    double DiffusivityMax() const
    {
        const double CpMin = P.bPhase ? std::min(P.CpSolid, P.CpLiquid) : P.Cp;
        return P.K / (P.Rho * CpMin);
    }
    double StableDtBaseLimit() const
    {
        // Explicit conservative diffusion stability: alpha*dt/dx^2 <= 0.5.
        return 0.5 * P.Dx * P.Dx / DiffusivityMax();
    }
    void Init(const ThermalParams& InP, const std::vector<double>& T0, double InDtBase)
    {
        P = InP;
        Grid.Init(P.N, 1, P.Dx, InDtBase, false);
        for (int C = 0; C < P.N; ++C) Grid.U[0][C] = EnthalpyOfT(T0[C]);
        Grid.Pending[0].assign(P.N, 0.0);
    }
    void Flux(int C, const FieldArray& U, double Out[4])
    {
        const int R = (C + 1 == P.N) ? 0 : C + 1;
        const double TL = TempFromEnthalpy(U[0][C]);
        const double TR = TempFromEnthalpy(U[0][R]);
        Out[0] = P.K * P.Area * (TL - TR) / P.Dx;
        Out[1] = Out[2] = Out[3] = 0.0;
    }
    template <class SourceFn>
    void AdvanceTick(SourceFn&& Source)
    {
        Grid.AdvanceTick(
            [this](int C, const FieldArray& U, double Out[4]) { Flux(C, U, Out); },
            [&](int C, double DtCell, FieldArray& U) { Source(C, DtCell, U); },
            [this](int C, const FieldArray& Pending, const FieldArray&)
            {
                return std::fabs(Pending[0][C]) > P.WakeEnergyJ;
            });
    }
    void AdvanceTickNoSource() { AdvanceTick([](int, double, FieldArray&) {}); }
    double TotalEnthalpy() const { return Grid.TotalField(0); }
    double MaxTemp() const
    {
        double M = -1e300;
        for (int C = 0; C < P.N; ++C) M = std::max(M, TempOfCell(C));
        return M;
    }
    double MinTemp() const
    {
        double M = 1e300;
        for (int C = 0; C < P.N; ++C) M = std::min(M, TempOfCell(C));
        return M;
    }
    double L2TempError(const std::vector<double>& Ref) const
    {
        double S = 0;
        for (int C = 0; C < P.N; ++C) { const double D = TempOfCell(C) - Ref[C]; S += D * D; }
        return std::sqrt(S / std::max(1, P.N));
    }
    double MaxTempError(const std::vector<double>& Ref) const
    {
        double M = 0;
        for (int C = 0; C < P.N; ++C) M = std::max(M, std::fabs(TempOfCell(C) - Ref[C]));
        return M;
    }
    std::vector<double> Temperatures() const
    {
        std::vector<double> T(P.N);
        for (int C = 0; C < P.N; ++C) T[C] = TempOfCell(C);
        return T;
    }
    double LiquidMassKg() const
    {
        double S = 0;
        for (int C = 0; C < P.N; ++C) S += CellMass() * LiquidFractionFromEnthalpy(Grid.U[0][C]);
        return S;
    }
    bool HasNonFinite() const
    {
        for (int C = 0; C < P.N; ++C)
            if (!IsFinite(Grid.U[0][C]) || !IsFinite(Grid.Pending[0][C])) return true;
        return false;
    }
    StateHash HashState() const { return Grid.HashState(); }
};
}
