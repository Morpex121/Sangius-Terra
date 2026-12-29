// ADAPTIVE-TIME-CROSS-SYSTEM-RD-1: experiment E5 (advection-diffusion reaction
// front with positivity/stoichiometry/conservation and adaptive global/event steps).
#pragma once
#include "controllers.hpp"
#include "bench_report.hpp"

namespace AdaptiveTimeRD
{
inline void RunE5(std::vector<ScenarioResult>& Out)
{
    (void)Out;
    ReactionParams P; P.N = 128; P.Dx = 0.02; P.Velocity = 1.0; P.Diffusion = 0.005; P.RateK = 8.0;
    P.HeatJPerMol = 1.0e5; P.WakeAThreshold = 1e-12;
    const double DtBase = 0.0025; const int Ticks = 200;
    std::vector<double> A0(P.N, 0.0), B0(P.N, 0.0);
    for (int C = 0; C < 40; ++C) A0[C] = 1.0;
    // Fine reference (4x smaller dt).
    ReactionModel Ref; Ref.Init(P, A0, B0, DtBase / 4.0);
    for (int T = 0; T < Ticks * 4; ++T) Ref.AdvanceTick();
    const std::vector<double> RefA = Ref.FieldA(), RefB = Ref.FieldB();
    const double RefTotal = [&]() { double S = 0; for (double X : RefA) S += X; for (double X : RefB) S += X; return S * P.Dx; }();
    const double FrontRef = Ref.FrontPosition();
    const double InitialTotal = [&]() { double S = 0; for (double X : A0) S += X; for (double X : B0) S += X; return S * P.Dx; }();

    AdaptiveConfig GCfg; GCfg.ControlTicks = 4; GCfg.ThrFine = 0.05; GCfg.ThrMid = 0.02; GCfg.ThrCoarse = 0.005;
    GCfg.ThrSleep = 1e-5; GCfg.DownRatio = 0.5; GCfg.HoldControls = 2; GCfg.MinDwellTicks = 16; GCfg.bAllowSleep = false;
    const char* Variants[] = {"fixed_fine", "fixed_coarse4", "adaptive_global", "adaptive_event_sleep"};
    for (const char* VName : Variants)
    {
        ScenarioResult Res; Res.Experiment = "E5"; Res.Scenario = "reaction_front_A_to_B_N128"; Res.Variant = VName;
        Res.N = P.N; Res.Seed = 5; Res.Samples = 7; uint64 FirstHash = 0; bool bDet = true;
        for (int S = 0; S < Res.Samples; ++S)
        {
            ReactionModel M; M.Init(P, A0, B0, DtBase);
            const std::string V(VName);
            if (V == "fixed_coarse4") M.Grid.SetAllLevels(4);
            else if (V == "adaptive_event_sleep") { for (int C = 0; C < P.N; ++C) if (A0[C] <= 0.0) M.Grid.Level[C] = 0; }
            else M.Grid.SetAllLevels(1);
            ControllerState GSt; GSt.bInit = false;
            std::vector<long long> Calm(P.N, 0), LastSwitch(P.N, 0);
            SampleMetrics Sm; double T0 = NowNs();
            for (int Tick = 1; Tick <= Ticks; ++Tick)
            {
                if (V == "adaptive_global")
                {
                    const double C0 = NowNs();
                    ControlReactionGlobal(M, GCfg, GSt, Tick);
                    Sm.ControlNs += NowNs() - C0;
                }
                else if (V == "adaptive_event_sleep")
                {
                    const double C0 = NowNs();
                    if (Tick % 4 == 0)
                    {
                        for (int C = 0; C < P.N; ++C)
                        {
                            const int L = M.Grid.Level[C];
                            if (L == 0) continue;
                            const double A = M.Grid.U[0][C] / P.Dx;
                            if (A < 1e-5) ++Calm[C]; else Calm[C] = 0;
                            if (Calm[C] >= 4 && (Tick - LastSwitch[C]) >= 16)
                            {
                                M.Grid.SetLevel(C, 0, true); LastSwitch[C] = Tick; ++Sm.LevelSwitches;
                            }
                        }
                    }
                    Sm.ControlNs += NowNs() - C0;
                }
                const double K0 = NowNs();
                M.AdvanceTick();
                Sm.KernelNs += NowNs() - K0;
            }
            Sm.TotalNs = NowNs() - T0;
            Sm.FaceEvals = M.Grid.Stats.FaceEvals; Sm.CellUpdates = M.Grid.Stats.CellUpdates;
            Sm.ActiveCellTicks = M.Grid.Stats.ActiveCellTicks; Sm.CrossLevelFaces = M.Grid.Stats.CrossLevelFaces;
            Sm.SyncTicks = M.Grid.Stats.SyncTicks; Sm.WakeEvents = M.Grid.Stats.WakeEvents;
            Sm.LevelSwitches = M.Grid.Stats.LevelSwitches; Sm.BytesCopied = M.Grid.Stats.BytesCopied;
            Sm.ErrorL2 = M.L2Error(RefA, RefB);
            Sm.MinSpecies = std::min(M.MinA(), M.MinB());
            const double TotalNow = M.SumA() + M.SumB();
            Sm.ConservationRel = std::fabs(TotalNow - InitialTotal) / std::max(1e-30, std::fabs(InitialTotal));
            const double EReact = M.SumEnergy();
            const double LedgerErr = std::fabs(EReact - M.ReactionHeatJ) / std::max(1.0, std::fabs(M.ReactionHeatJ));
            Sm.LinearInvRel = LedgerErr;
            Sm.FrontPos = M.FrontPosition(); Sm.FrontRef = FrontRef;
            Sm.FrontCellsErr = std::fabs(Sm.FrontPos - FrontRef) / P.Dx;
            Sm.Hash = M.HashState().H; Sm.NoNaN = !M.HasNonFinite();
            Sm.Deterministic = bDet; Sm.Parity = bDet; Sm.HashRef = Ref.HashState().H;
            if (S == 0) FirstHash = Sm.Hash; else if (Sm.Hash != FirstHash) bDet = false;
            Res.Runs.push_back(Sm);
        }
        Res.Runs.back().Deterministic = bDet;
        Res.Emit();
    }
    (void)RefTotal;
}
}
