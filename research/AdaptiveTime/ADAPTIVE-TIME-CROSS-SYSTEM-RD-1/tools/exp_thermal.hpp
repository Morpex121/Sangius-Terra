// ADAPTIVE-TIME-CROSS-SYSTEM-RD-1: experiments E1 (stable state), E2 (two-step
// thermal conduction + analytic cosine), E4 (coupled thermal/phase cycle).
#pragma once
#include "controllers.hpp"
#include "bench_report.hpp"
#include <functional>

namespace AdaptiveTimeRD
{
using ThermalSetupFn = void (*)(ThermalModel&, double);

struct ThermalRunConfig
{
    const char* Variant = "fixed_fine";
    int Mode = 0; // 0 fixed fine, 1 fixed coarse4, 2 multirate fixed left1/right4, 3 adaptive
    int LeftLevel = 1, RightLevel = 4;
    AdaptiveConfig Ctrl;
    bool bTwoRegion = false;
    int Ticks = 2000;
    double DtBase = 0.05;
};

template <class PostTickFn>
inline SampleMetrics RunThermalScenario(ThermalModel& M, const ThermalRunConfig& Cfg, ControllerState& St,
    double& ExternalJ, PostTickFn&& PostTick, bool bMeasureControl = true)
{
    SampleMetrics Sm;
    const double T0 = NowNs();
    for (int Tick = 1; Tick <= Cfg.Ticks; ++Tick)
    {
        if (Cfg.Mode == 3)
        {
            const double C0 = NowNs();
            ControlThermalGrad(M, Cfg.Ctrl, St, Tick);
            Sm.ControlNs += NowNs() - C0;
            PostTick(Tick, M, ExternalJ);
            const double C1 = NowNs();
            M.AdvanceTickNoSource();
            Sm.KernelNs += NowNs() - C1;
            if (M.P.bPhase) Sm.PeakLiquidKg = std::max(Sm.PeakLiquidKg, M.LiquidMassKg());
        }
        else
        {
            PostTick(Tick, M, ExternalJ);
            const double C1 = NowNs();
            M.AdvanceTickNoSource();
            Sm.KernelNs += NowNs() - C1;
            if (M.P.bPhase) Sm.PeakLiquidKg = std::max(Sm.PeakLiquidKg, M.LiquidMassKg());
        }
    }
    Sm.TotalNs = NowNs() - T0;
    (void)ExternalJ; (void)bMeasureControl;
    Sm.FaceEvals = M.Grid.Stats.FaceEvals; Sm.CellUpdates = M.Grid.Stats.CellUpdates;
    Sm.ActiveCellTicks = M.Grid.Stats.ActiveCellTicks; Sm.CrossLevelFaces = M.Grid.Stats.CrossLevelFaces;
    Sm.SyncTicks = M.Grid.Stats.SyncTicks; Sm.WakeEvents = M.Grid.Stats.WakeEvents;
    Sm.LevelSwitches = M.Grid.Stats.LevelSwitches; Sm.BytesCopied = M.Grid.Stats.BytesCopied;
    Sm.ExternalWakes = M.Grid.Stats.ExternalWakes;
    Sm.Hash = M.HashState().H;
    Sm.NoNaN = !M.HasNonFinite();
    return Sm;
}

inline ScenarioResult MeasureThermalVariant(const char* Exp, const char* Scenario, const ThermalRunConfig& Cfg,
    const ThermalParams& P, const std::vector<double>& T0, double DtBase, int Samples, int Seed,
    double FinalTime, double AnalyticMean, double AnalyticAmp, double AnalyticAlpha,
    std::function<void(int, ThermalModel&, double&)> PostTick, const std::vector<double>& RefT)
{
    ScenarioResult Res; Res.Experiment = Exp; Res.Scenario = Scenario; Res.Variant = Cfg.Variant;
    Res.N = P.N; Res.Seed = Seed; Res.Samples = Samples;
    uint64 FirstHash = 0; bool bDet = true;
    for (int S = 0; S < Samples; ++S)
    {
        ThermalModel M; M.Init(P, T0, DtBase);
        if (Cfg.bTwoRegion)
        {
            for (int C = 0; C < P.N / 2; ++C) M.Grid.Level[C] = Cfg.LeftLevel;
            for (int C = P.N / 2; C < P.N; ++C) M.Grid.Level[C] = Cfg.RightLevel;
        }
        else if (Cfg.Mode == 1) M.Grid.SetAllLevels(4);
        else M.Grid.SetAllLevels(1);
        ControllerState St; St.bInit = false;
        double ExternalJ = 0.0;
        auto A0 = Allocs();
        const uint64 AC0 = A0.Calls, AB0 = A0.Bytes;
        SampleMetrics Sm = RunThermalScenario(M, Cfg, St, ExternalJ,
            [&](int Tick, ThermalModel& MM, double& EJ) { if (PostTick) PostTick(Tick, MM, EJ); });
        if (S == 0) FirstHash = Sm.Hash; else if (Sm.Hash != FirstHash) bDet = false;
        const double Initial = [&]() { double S0 = 0; for (int C = 0; C < P.N; ++C) S0 += M.EnthalpyOfT(T0[C]); return S0; }();
        const double Final = M.TotalEnthalpy();
        Sm.ConservationRel = std::fabs(Final - (Initial + ExternalJ)) / std::max(1.0, std::fabs(Initial + ExternalJ));
        Sm.MassRel = 0.0;
        Sm.LiquidMassKg = M.LiquidMassKg();
        Sm.MaxTemp = M.MaxTemp(); Sm.MinTemp = M.MinTemp(); Sm.ExternalJ = ExternalJ;
        Sm.NoNaN = Sm.NoNaN && std::isfinite(Final);
        if (!RefT.empty()) { Sm.ErrorL2 = M.L2TempError(RefT); Sm.ErrorMax = M.MaxTempError(RefT); }
        if (AnalyticAlpha > 0.0)
        {
            double S2 = 0, Mx = 0; const double L = P.N * P.Dx;
            for (int C = 0; C < P.N; ++C)
            {
                const double X = (C + 0.5) * P.Dx;
                const double Exact = AnalyticMean + AnalyticAmp * std::cos(3.14159265358979323846 * X / L) *
                    std::exp(-AnalyticAlpha * 9.869604401089358 * FinalTime / (L * L));
                const double D = M.TempOfCell(C) - Exact; S2 += D * D; Mx = std::max(Mx, std::fabs(D));
            }
            Sm.AnalyticL2 = std::sqrt(S2 / std::max(1, P.N)); Sm.AnalyticMax = Mx;
        }
        Sm.AllocCalls = static_cast<long long>(Allocs().Calls - AC0);
        Sm.AllocBytes = static_cast<long long>(Allocs().Bytes - AB0);
        Sm.Deterministic = bDet; Sm.Parity = bDet; Sm.HashRef = RefT.empty() ? 0 : Sm.Hash;
        Res.Runs.push_back(Sm);
    }
    Res.Runs.back().Deterministic = bDet;
    Res.Emit();
    return Res;
}

// Shared thermal fine reference builder.
inline std::vector<double> RunThermalReference(const ThermalParams& P, const std::vector<double>& T0,
    double DtFine, int Ticks, int RefLevel = 1)
{
    ThermalModel R; R.Init(P, T0, DtFine);
    if (RefLevel != 1) R.Grid.SetAllLevels(RefLevel);
    for (int T = 1; T <= Ticks; ++T) R.AdvanceTickNoSource();
    return R.Temperatures();
}

inline void RunE1(std::vector<ScenarioResult>& Out)
{
    (void)Out;
    ThermalParams P; P.N = 256; P.Dx = 0.01; P.Area = 1.0; P.Rho = 1000; P.Cp = 1000; P.K = 100;
    P.bPhase = false; P.WakeEnergyJ = 1e-6;
    const double DtBase = 0.05; const int Ticks = 2000;
    std::vector<double> T0(P.N, 300.0);
    std::vector<double> RefT = T0;
    AdaptiveConfig Cfg; Cfg.ControlTicks = 8; Cfg.ThrFine = 0.1; Cfg.ThrMid = 0.02; Cfg.ThrCoarse = 0.005;
    Cfg.ThrSleep = 0.001; Cfg.HoldControls = 4; Cfg.MinDwellTicks = 8; Cfg.bAllowSleep = true;
    const char* Variants[] = {"fixed_fine", "fixed_coarse4", "adaptive_event"};
    for (const char* V : Variants)
    {
        ThermalRunConfig RC; RC.Variant = V; RC.Ticks = Ticks;
        RC.Mode = (std::string(V) == "fixed_fine") ? 0 : (std::string(V) == "fixed_coarse4" ? 1 : 3);
        RC.Ctrl = Cfg;
        MeasureThermalVariant("E1", "stable_uniform_T300_N256", RC, P, T0, DtBase, 7, 1, 0.0, 300, 0, 0,
            [](int, ThermalModel&, double&) {}, RefT);
    }
}

inline void RunE2(std::vector<ScenarioResult>& Out)
{
    (void)Out;
    ThermalParams P; P.N = 64; P.Dx = 0.01; P.Area = 1.0; P.Rho = 1000; P.Cp = 1000; P.K = 100; P.bPhase = false;
    const double DtBase = 0.05; const int Ticks = 2000; const double FinalTime = Ticks * DtBase;
    const double L = P.N * P.Dx; const double Mean = 300.0, Amp = 20.0;
    std::vector<double> T0(P.N);
    for (int C = 0; C < P.N; ++C)
    {
        const double X = (C + 0.5) * P.Dx;
        T0[C] = Mean + Amp * std::cos(3.14159265358979323846 * X / L);
    }
    const double Alpha = P.K / (P.Rho * P.Cp);
    std::vector<double> RefT = RunThermalReference(P, T0, 0.0125, static_cast<int>(std::llround(FinalTime / 0.0125)), 1);
    AdaptiveConfig Cfg; Cfg.ControlTicks = 8; Cfg.ThrFine = 0.5; Cfg.ThrMid = 0.2; Cfg.ThrCoarse = 0.05;
    Cfg.ThrSleep = 1e-5; Cfg.DownRatio = 0.5; Cfg.HoldControls = 2; Cfg.MinDwellTicks = 32; Cfg.bAllowSleep = false;
    struct V { const char* Name; ThermalRunConfig RC; };
    std::vector<V> Vs;
    { ThermalRunConfig R; R.Variant = "fixed_fine"; R.Mode = 0; R.Ctrl = Cfg; Vs.push_back({R.Variant, R}); }
    { ThermalRunConfig R; R.Variant = "fixed_coarse4"; R.Mode = 1; R.Ctrl = Cfg; Vs.push_back({R.Variant, R}); }
    { ThermalRunConfig R; R.Variant = "multirate_1_2"; R.Mode = 2; R.LeftLevel = 1; R.RightLevel = 2; R.bTwoRegion = true; R.Ctrl = Cfg; Vs.push_back({R.Variant, R}); }
    { ThermalRunConfig R; R.Variant = "multirate_1_4"; R.Mode = 2; R.LeftLevel = 1; R.RightLevel = 4; R.bTwoRegion = true; R.Ctrl = Cfg; Vs.push_back({R.Variant, R}); }
    { ThermalRunConfig R; R.Variant = "adaptive"; R.Mode = 3; R.Ctrl = Cfg; Vs.push_back({R.Variant, R}); }
    for (auto& V : Vs)
    {
        V.RC.Ticks = Ticks;
        MeasureThermalVariant("E2", "cosine_conduction_two_steps_N64", V.RC, P, T0, DtBase, 7, 2, FinalTime,
            Mean, Amp, Alpha, [](int, ThermalModel&, double&) {}, RefT);
    }
}

inline void RunE4(std::vector<ScenarioResult>& Out)
{
    (void)Out;
    ThermalParams P; P.N = 32; P.Dx = 0.02; P.Area = 0.01; P.Rho = 1000; P.K = 100; P.bPhase = true;
    P.Tm = 273.15; P.Latent = 350016.0; P.CpSolid = 2090.0; P.CpLiquid = 4217.0;
    P.WakeEnergyJ = 4.0;
    const double DtBase = 0.5; const int Ticks = 400;
    std::vector<double> T0(P.N, 263.15);
    auto Heat = [DtBase](int Tick, ThermalModel& M, double& EJ)
    {
        double Power = 0.0;
        if (Tick <= 100) Power = 4000.0;
        else if (Tick > 150 && Tick <= 250) Power = -4000.0;
        if (Power != 0.0)
        {
            if (M.Grid.Level[0] == 0) M.Grid.RequestWake(0);
            const int L = std::max(1, M.Grid.Level[0]);
            const long long NextTick = M.Grid.Tick + 1;
            if (NextTick % L == 0)
            {
                const double EJAdd = Power * DtBase * L;
                M.Grid.U[0][0] += EJAdd;
                EJ += EJAdd;
            }
        }
    };
    // Fine reference (4x finer base dt, same physical schedule scaled in time).
    double RefDt = 0.125; int RefTicks = static_cast<int>(std::llround(Ticks * DtBase / RefDt));
    ThermalModel RefM; RefM.Init(P, T0, RefDt);
    double RefExternal = 0.0;
    for (int Tick = 1; Tick <= RefTicks; ++Tick)
    {
        const double Time = Tick * RefDt;
        if (Time <= 50.0 + 1e-9) { RefM.Grid.U[0][0] += 2000.0 * (RefDt / DtBase); RefExternal += 2000.0 * (RefDt / DtBase); }
        else if (Time > 75.0 - 1e-9 && Time <= 125.0 + 1e-9) { RefM.Grid.U[0][0] -= 2000.0 * (RefDt / DtBase); RefExternal -= 2000.0 * (RefDt / DtBase); }
        RefM.AdvanceTickNoSource();
    }
    std::vector<double> RefT = RefM.Temperatures();
    const double RefLiquid = RefM.LiquidMassKg();
    AdaptiveConfig Cfg; Cfg.ControlTicks = 4; Cfg.ThrFine = 2.0; Cfg.ThrMid = 0.5; Cfg.ThrCoarse = 0.1;
    Cfg.ThrSleep = 1e-4; Cfg.DownRatio = 0.5; Cfg.HoldControls = 4; Cfg.MinDwellTicks = 8; Cfg.bAllowSleep = true;
    std::vector<std::pair<const char*, ThermalRunConfig>> Vs;
    { ThermalRunConfig R; R.Variant = "fixed_fine"; R.Mode = 0; R.Ctrl = Cfg; Vs.emplace_back(R.Variant, R); }
    { ThermalRunConfig R; R.Variant = "fixed_coarse4"; R.Mode = 1; R.Ctrl = Cfg; Vs.emplace_back(R.Variant, R); }
    { ThermalRunConfig R; R.Variant = "multirate_1_2"; R.Mode = 2; R.LeftLevel = 1; R.RightLevel = 2; R.bTwoRegion = true; R.Ctrl = Cfg; Vs.emplace_back(R.Variant, R); }
    { ThermalRunConfig R; R.Variant = "adaptive"; R.Mode = 3; R.Ctrl = Cfg; Vs.emplace_back(R.Variant, R); }
    for (auto& V : Vs)
    {
        ThermalRunConfig RC = V.second; RC.Ticks = Ticks;
        auto Res = MeasureThermalVariant("E4", "heat_melt_freeze_cycle_N32", RC, P, T0, DtBase, 5, 4,
            Ticks * DtBase, 0, 0, 0,
            [Heat](int Tick, ThermalModel& M, double& EJ) { Heat(Tick, M, EJ); }, RefT);
        (void)Res;
    }
}
}
