// ADAPTIVE-TIME-CROSS-SYSTEM-RD-1: bounded hysteresis controllers for the
// offline models. Activity thresholds are physical numerical indicators
// (temperature gradient / pressure amplitude / field change), never camera or
// visual importance. Scheduler cost is measured by the caller.
#pragma once
#include "thermal_model.hpp"
#include "wave_model.hpp"
#include "reaction_model.hpp"

namespace AdaptiveTimeRD
{
struct AdaptiveConfig
{
    int ControlTicks = 8;
    double ThrFine = 0.05;
    double ThrMid = 0.02;
    double ThrCoarse = 0.005;
    double ThrSleep = 1e-4;
    double DownRatio = 0.5;
    int HoldControls = 4;
    int MinDwellTicks = 16;
    bool bAllowSleep = true;
    bool bGlobal = false;
};

struct ControllerState
{
    std::vector<long long> Calm;
    std::vector<long long> LastSwitchTick;
    std::vector<double> LastField;
    bool bInit = false;
    long long Updates = 0, Promotions = 0, Demotions = 0, Sleeps = 0, GlobalSwitches = 0;
    int CurrentGlobalLevel = 1;

    void Reset(int N)
    {
        Calm.assign(N, 0);
        LastSwitchTick.assign(N, 0);
        LastField.assign(N, 0.0);
        bInit = false;
        Updates = Promotions = Demotions = Sleeps = GlobalSwitches = 0;
        CurrentGlobalLevel = 1;
    }
};

inline int DesiredLevel(double Ind, const AdaptiveConfig& Cfg)
{
    if (Ind > Cfg.ThrFine) return 1;
    if (Ind > Cfg.ThrMid) return 2;
    if (Ind > Cfg.ThrCoarse) return 4;
    if (Cfg.bAllowSleep && Ind < Cfg.ThrSleep) return 0;
    return 4;
}

// One logical cell/region step level with hysteresis. Waking from sleep is
// physical (pending flux or external event), never an activity heuristic.
inline int HystereticLevel(double Ind, int Current, long long Tick, long long& LastSwitch, long long& Calm,
    const AdaptiveConfig& Cfg, ControllerState& St)
{
    const int D = DesiredLevel(Ind, Cfg);
    if (D > 0 && D < Current) // promotion to finer step (immediate)
    {
        if (Current != D) { ++St.Promotions; LastSwitch = Tick; }
        Calm = 0;
        return D;
    }
    if (Current == 0) return 0;
    if (D == Current) { Calm = 0; return Current; }
    double DownThreshold = Cfg.DownRatio * Cfg.ThrCoarse;
    if (Current == 1) DownThreshold = Cfg.DownRatio * Cfg.ThrFine;
    else if (Current == 2) DownThreshold = Cfg.DownRatio * Cfg.ThrMid;
    else if (Current == 4) DownThreshold = Cfg.DownRatio * Cfg.ThrCoarse;
    int TargetD = D;
    if (TargetD == 0 && !Cfg.bAllowSleep) TargetD = 4;
    bool bCalm = (Ind < DownThreshold) || (TargetD == 0 && Ind < Cfg.ThrSleep);
    if (bCalm)
    {
        ++Calm;
        if (Calm >= Cfg.HoldControls && (Tick - LastSwitch) >= Cfg.MinDwellTicks)
        {
            if (TargetD != Current) { ++St.Demotions; if (TargetD == 0) ++St.Sleeps; LastSwitch = Tick; }
            Calm = 0;
            return TargetD;
        }
    }
    else Calm = 0;
    return Current;
}

// Thermal activity measured as max adjacent temperature difference (K).
inline void ControlThermalGrad(ThermalModel& M, const AdaptiveConfig& Cfg, ControllerState& St, long long Tick)
{
    if (Tick % Cfg.ControlTicks != 0) return;
    ++St.Updates;
    if (!St.bInit) { St.Reset(M.P.N); St.bInit = true; }
    for (int C = 0; C < M.P.N; ++C)
    {
        const double TC = M.TempOfCell(C);
        const double TL = (C > 0) ? M.TempOfCell(C - 1) : TC;
        const double TR = (C + 1 < M.P.N) ? M.TempOfCell(C + 1) : TC;
        const double Ind = std::max(std::fabs(TC - TL), std::fabs(TC - TR));
        const int Cur = M.Grid.Level[C];
        const int NewLevel = HystereticLevel(Ind, Cur, Tick, St.LastSwitchTick[C], St.Calm[C], Cfg, St);
        M.Grid.SetLevel(C, NewLevel, true);
    }
}

// Wave activity measured as adjacent pressure difference normalized to initial A.
inline void ControlWave(WaveModel& M, const AdaptiveConfig& Cfg, ControllerState& St, long long Tick, double PressureScale)
{
    if (Tick % Cfg.ControlTicks != 0) return;
    ++St.Updates;
    if (!St.bInit) { St.Reset(M.P.N); St.bInit = true; }
    for (int C = 0; C < M.P.N; ++C)
    {
        const double PC = M.Pressure(C);
        const double PL = M.Pressure(C > 0 ? C - 1 : M.P.N - 1);
        const double PR = M.Pressure(C + 1 < M.P.N ? C + 1 : 0);
        const double Ind = std::max(std::fabs(PC), std::max(std::fabs(PC - PL), std::fabs(PC - PR))) / std::max(1e-30, PressureScale);
        const int Cur = M.Grid.Level[C];
        const int NewLevel = HystereticLevel(Ind, Cur, Tick, St.LastSwitchTick[C], St.Calm[C], Cfg, St);
        M.Grid.SetLevel(C, NewLevel, true);
    }
}

// Reaction global adaptive level from max concentration change since last control.
inline void ControlReactionGlobal(ReactionModel& M, const AdaptiveConfig& Cfg, ControllerState& St, long long Tick)
{
    if (Tick % Cfg.ControlTicks != 0) return;
    ++St.Updates;
    if (!St.bInit)
    {
        St.Reset(M.P.N);
        St.bInit = true;
        for (int C = 0; C < M.P.N; ++C) St.LastField[C] = M.Grid.U[0][C] / M.P.Dx;
    }
    double MaxChange = 0.0;
    for (int C = 0; C < M.P.N; ++C)
    {
        const double A = M.Grid.U[0][C] / M.P.Dx;
        MaxChange = std::max(MaxChange, std::fabs(A - St.LastField[C]));
        St.LastField[C] = A;
    }
    long long Calm = St.Calm[0];
    const int NewLevel = HystereticLevel(MaxChange, St.CurrentGlobalLevel, Tick, St.LastSwitchTick[0], Calm, Cfg, St);
    St.Calm[0] = Calm;
    if (NewLevel != St.CurrentGlobalLevel && NewLevel > 0)
    {
        St.GlobalSwitches++;
        St.CurrentGlobalLevel = NewLevel;
        for (int C = 0; C < M.P.N; ++C) M.Grid.SetLevel(C, NewLevel, false);
    }
}
}
