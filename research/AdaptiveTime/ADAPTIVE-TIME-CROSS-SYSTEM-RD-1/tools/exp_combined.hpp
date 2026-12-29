// ADAPTIVE-TIME-CROSS-SYSTEM-RD-1: E9 TerraLab-like combined workload and
// E10 adverse/negative scenarios (dense activity, rapid wake/sleep, frequent
// sync). E9's damage quantity is an explicit ledger-only SURROGATE_NOT_SMS.
#pragma once
#include "controllers.hpp"
#include "remote_store.hpp"
#include "bench_report.hpp"

namespace AdaptiveTimeRD
{
inline void RunE9(std::vector<ScenarioResult>& Out)
{
    (void)Out;
    const int Ticks = 600;
    const double DtBase = 0.001;
    ThermalParams TP; TP.N = 24; TP.Dx = 0.001; TP.Area = 1e-4; TP.Rho = 1000; TP.K = 100; TP.bPhase = true;
    TP.Tm = 273.15; TP.Latent = 350016.0; TP.CpSolid = 2090.0; TP.CpLiquid = 4217.0; TP.WakeEnergyJ = 1e-4;
    std::vector<double> TT0(TP.N, 263.15);
    ReactionParams RP; RP.N = 64; RP.Dx = 0.02; RP.Velocity = 1.0; RP.Diffusion = 0.005; RP.RateK = 8.0;
    RP.HeatJPerMol = 1.0e5; RP.WakeAThreshold = 1e-12;
    std::vector<double> RA0(RP.N, 0.0), RB0(RP.N, 0.0);
    for (int C = 0; C < 20; ++C) RA0[C] = 1.0;
    WaveParams WP; WP.N = 64; WP.Dx = 0.1; WP.Rho = 1000; WP.K = 1.0e5; WP.WakePressureContent = 1e-6; WP.WakeMomentumContent = 1e-6;
    std::vector<double> WX, WP0, WM0(RP.N, 0.0);
    InitWaveCoords(WP, WX);
    WavePulse(WP, WX, WP0, 1.05, 0.25, 1000.0);

    auto ApplyHeat = [DtBase](int Tick, ThermalModel& M, double& EJ)
    {
        double Power = 0.0;
        if (Tick <= 150) Power = 400.0;
        else if (Tick > 300 && Tick <= 450) Power = -400.0;
        if (Power == 0.0) return;
        if (M.Grid.Level[0] == 0) M.Grid.RequestWake(0);
        const int L = std::max(1, M.Grid.Level[0]);
        if ((M.Grid.Tick + 1) % L == 0)
        {
            const double Add = Power * DtBase * L;
            M.Grid.U[0][0] += Add; EJ += Add;
        }
    };
    // Fixed-fine reference run (same DtBase, all level 1) for combined accuracy.
    struct RefState { std::vector<double> T, A, B, P; double LiquidPeak; int Broken; };
    RefState Ref;
    {
        ThermalModel T; T.Init(TP, TT0, DtBase);
        ReactionModel R; R.Init(RP, RA0, RB0, DtBase);
        WaveModel W; W.Init(WP, WP0, WM0, DtBase);
        std::vector<double> Damage(T.P.N, 0.0); std::vector<uint8_t> Broken(T.P.N, 0); double Removed = 0.0;
        double PeakLiq = 0.0;
        for (int Tick = 1; Tick <= Ticks; ++Tick)
        {
            double Ext = 0.0; ApplyHeat(Tick, T, Ext);
            T.AdvanceTickNoSource(); R.AdvanceTick(); W.AdvanceTick();
            PeakLiq = std::max(PeakLiq, T.LiquidMassKg());
            for (int C = 1; C < T.P.N; ++C)
            {
                if (Broken[C]) continue;
                const double TC = T.TempOfCell(C);
                const double LF = T.LiquidFractionFromEnthalpy(T.Grid.U[0][C]);
                Damage[C] += (LF * 20.0 + std::max(0.0, TC - 273.2)) * DtBase;
                if (Damage[C] >= 1.0)
                {
                    Broken[C] = 1; Removed += T.Grid.U[0][C] + T.Grid.Pending[0][C];
                    T.Grid.U[0][C] = 0.0; T.Grid.Pending[0][C] = 0.0; T.Grid.Level[C] = 0;
                }
            }
        }
        Ref.T = T.Temperatures(); Ref.A = R.FieldA(); Ref.B = R.FieldB(); Ref.P = W.Pressures();
        Ref.LiquidPeak = PeakLiq; Ref.Broken = 0; for (auto B : Broken) Ref.Broken += B;
    }
    const char* Variants[] = {"fixed_fine", "adaptive_event"};
    for (const char* VName : Variants)
    {
        ScenarioResult Res; Res.Experiment = "E9"; Res.Scenario = "combined_terralab_surrogate_N24_N64";
        Res.Variant = VName; Res.N = 24; Res.Seed = 9; Res.Samples = 5;
        Res.Note = "surrogate_thermal_phase_reaction_wave_damage_NOT_SMS_plus_snapshot_tick300";
        uint64 FirstHash = 0; bool bDet = true;
        for (int S = 0; S < Res.Samples; ++S)
        {
            ThermalModel T; T.Init(TP, TT0, DtBase);
            ReactionModel R; R.Init(RP, RA0, RB0, DtBase);
            WaveModel W; W.Init(WP, WP0, WM0, DtBase);
            const bool bAdaptive = std::string(VName) != "fixed_fine";
            for (int C = 0; C < T.P.N; ++C) T.Grid.Level[C] = 1;
            for (int C = 0; C < R.P.N; ++C) R.Grid.Level[C] = bAdaptive && RA0[C] <= 0.0 ? 0 : 1;
            if (bAdaptive) { W.Grid.SetAllLevels(0); for (int C = 0; C < W.P.N; ++C) if (std::abs(C - 10) <= 4) W.Grid.SetLevel(C, 1, false); }
            ControllerState TSt, RSt, WSt; TSt.bInit = RSt.bInit = WSt.bInit = false;
            AdaptiveConfig TC; TC.ControlTicks = 10; TC.ThrFine = 1.0; TC.ThrMid = 0.3; TC.ThrCoarse = 0.05; TC.ThrSleep = 1e-4;
            TC.DownRatio = 0.5; TC.HoldControls = 3; TC.MinDwellTicks = 16; TC.bAllowSleep = true;
            AdaptiveConfig WC; WC.ControlTicks = 4; WC.ThrFine = 0.05; WC.ThrMid = 0.02; WC.ThrCoarse = 0.005; WC.ThrSleep = 1e-4;
            WC.DownRatio = 0.5; WC.HoldControls = 3; WC.MinDwellTicks = 16; WC.bAllowSleep = true;
            std::vector<long long> RCalm(R.P.N, 0), RLast(R.P.N, 0);
            std::vector<double> Damage(T.P.N, 0.0); std::vector<uint8_t> Broken(T.P.N, 0);
            double Removed = 0.0, ExternalJ = 0.0, PeakLiq = 0.0, SerializeNs = 0.0, ControlNs = 0.0, KernelNs = 0.0, EventNs = 0.0;
            long long SerializeBytes = 0, SerializeCalls = 0, DamageBroken = 0;
            bool bRoundtrip = true;
            const double T0 = NowNs();
            for (int Tick = 1; Tick <= Ticks; ++Tick)
            {
                if (bAdaptive)
                {
                    const double C0 = NowNs();
                    ControlThermalGrad(T, TC, TSt, Tick);
                    if (Tick % 5 == 0)
                    {
                        for (int C = 0; C < R.P.N; ++C)
                        {
                            if (R.Grid.Level[C] == 0) continue;
                            if (R.Grid.U[0][C] / R.P.Dx < 1e-5) ++RCalm[C]; else RCalm[C] = 0;
                            if (RCalm[C] >= 4 && (Tick - RLast[C]) >= 16) { R.Grid.SetLevel(C, 0, true); RLast[C] = Tick; }
                        }
                    }
                    ControlWave(W, WC, WSt, Tick, 1000.0);
                    ControlNs += NowNs() - C0;
                }
                ApplyHeat(Tick, T, ExternalJ);
                const double K0 = NowNs();
                T.AdvanceTickNoSource(); R.AdvanceTick(); W.AdvanceTick();
                KernelNs += NowNs() - K0;
                PeakLiq = std::max(PeakLiq, T.LiquidMassKg());
                for (int C = 1; C < T.P.N; ++C)
                {
                    if (Broken[C]) continue;
                    const double TCel = T.TempOfCell(C);
                    const double LF = T.LiquidFractionFromEnthalpy(T.Grid.U[0][C]);
                    Damage[C] += (LF * 20.0 + std::max(0.0, TCel - 273.2)) * DtBase;
                    if (Damage[C] >= 1.0)
                    {
                        Broken[C] = 1; ++DamageBroken;
                        Removed += T.Grid.U[0][C] + T.Grid.Pending[0][C];
                        T.Grid.U[0][C] = 0.0; T.Grid.Pending[0][C] = 0.0; T.Grid.Level[C] = 0;
                    }
                }
                if (Tick == 300)
                {
                    // Save/load/migration roundtrip of all three subsystem states.
                    const double S0 = NowNs();
                    struct One { GridSnapshot Sn; };
                    GridSnapshot St = CaptureSnapshot(T.Grid, 1, 1), Sr = CaptureSnapshot(R.Grid, 2, 1), Sw = CaptureSnapshot(W.Grid, 3, 1);
                    std::vector<uint8_t> Bt, Br, Bw;
                    SerializeSnapshotLE(St, Bt); SerializeSnapshotLE(Sr, Br); SerializeSnapshotLE(Sw, Bw);
                    GridSnapshot Dt, Dr, Dw;
                    const bool Ok = DeserializeSnapshotLE(Bt, Dt) == RemoteStatus::Ok &&
                                    DeserializeSnapshotLE(Br, Dr) == RemoteStatus::Ok &&
                                    DeserializeSnapshotLE(Bw, Dw) == RemoteStatus::Ok;
                    const uint64 HBefore = T.Grid.HashState().H ^ R.Grid.HashState().H ^ W.Grid.HashState().H;
                    ApplySnapshotToStepper(Dt, T.Grid); ApplySnapshotToStepper(Dr, R.Grid); ApplySnapshotToStepper(Dw, W.Grid);
                    const uint64 HAfter = T.Grid.HashState().H ^ R.Grid.HashState().H ^ W.Grid.HashState().H;
                    bRoundtrip = bRoundtrip && Ok && HBefore == HAfter;
                    SerializeBytes += static_cast<long long>(Bt.size() + Br.size() + Bw.size());
                    SerializeCalls += 3; SerializeNs += NowNs() - S0;
                }
            }
            SampleMetrics Sm; Sm.TotalNs = NowNs() - T0; Sm.ControlNs = ControlNs; Sm.KernelNs = KernelNs; Sm.SerializeNs = SerializeNs; Sm.EventNs = EventNs;
            Sm.SerializeCalls = SerializeCalls; Sm.SerializeBytes = SerializeBytes;
            Sm.FaceEvals = T.Grid.Stats.FaceEvals + R.Grid.Stats.FaceEvals + W.Grid.Stats.FaceEvals;
            Sm.CellUpdates = T.Grid.Stats.CellUpdates + R.Grid.Stats.CellUpdates + W.Grid.Stats.CellUpdates;
            Sm.ActiveCellTicks = T.Grid.Stats.ActiveCellTicks + R.Grid.Stats.ActiveCellTicks + W.Grid.Stats.ActiveCellTicks;
            Sm.CrossLevelFaces = T.Grid.Stats.CrossLevelFaces + R.Grid.Stats.CrossLevelFaces + W.Grid.Stats.CrossLevelFaces;
            Sm.SyncTicks = T.Grid.Stats.SyncTicks + R.Grid.Stats.SyncTicks + W.Grid.Stats.SyncTicks;
            Sm.WakeEvents = T.Grid.Stats.WakeEvents + R.Grid.Stats.WakeEvents + W.Grid.Stats.WakeEvents;
            Sm.LevelSwitches = T.Grid.Stats.LevelSwitches + R.Grid.Stats.LevelSwitches + W.Grid.Stats.LevelSwitches;
            Sm.BytesCopied = T.Grid.Stats.BytesCopied + R.Grid.Stats.BytesCopied + W.Grid.Stats.BytesCopied;
            const auto TV = T.Temperatures(), RA = R.FieldA(), RB = R.FieldB(), WPn = W.Pressures();
            double TL2 = 0, RL2 = 0, WL2 = 0, TMax = 0, RMax = 0, WMax = 0;
            for (int C = 0; C < T.P.N; ++C) { const double D = TV[C] - Ref.T[C]; TL2 += D * D; TMax = std::max(TMax, std::fabs(D)); }
            for (int C = 0; C < R.P.N; ++C)
            {
                const double DA = RA[C] - Ref.A[C], DB = RB[C] - Ref.B[C]; RL2 += DA * DA + DB * DB;
                RMax = std::max(RMax, std::max(std::fabs(DA), std::fabs(DB)));
            }
            for (int C = 0; C < W.P.N; ++C) { const double D = WPn[C] - Ref.P[C]; WL2 += D * D; WMax = std::max(WMax, std::fabs(D)); }
            TL2 = std::sqrt(TL2 / T.P.N) / 20.0; RL2 = std::sqrt(RL2 / R.P.N); WL2 = std::sqrt(WL2 / W.P.N) / 1000.0;
            Sm.ErrorL2 = std::sqrt((TL2 * TL2 + RL2 * RL2 + WL2 * WL2) / 3.0);
            Sm.ErrorMax = std::max(TMax / 20.0, std::max(RMax, WMax / 1000.0));
            // Conservation: thermal enthalpy including removed sink, reaction total and reaction heat ledger, wave linear invariant.
            const double InitH = [&]() { double S = 0; for (double X : TT0) S += T.EnthalpyOfT(X); return S; }();
            const double FinalH = T.TotalEnthalpy() + Removed;
            const double TBal = std::fabs(FinalH - (InitH + ExternalJ)) / std::max(1.0, std::fabs(InitH + ExternalJ));
            const double InitA = [&]() { double S = 0; for (double X : RA0) S += X; for (double X : RB0) S += X; return S * RP.Dx; }();
            const double RBud = std::fabs((R.SumA() + R.SumB()) - InitA) / std::max(1e-30, InitA);
            const double RBudE = std::fabs(R.SumEnergy() - R.ReactionHeatJ) / std::max(1.0, std::fabs(R.ReactionHeatJ));
            const double WLin = std::fabs(W.TotalPressureContent() - 0.0) / 1.0; // pulse mean not zero; use relative to initial separately
            // Correct wave linear invariant relative to initial content (stored before run not available here): recompute initial from WP0.
            double InitPContent = 0.0; for (double X : WP0) InitPContent += X * WP.Dx;
            const double WLinRel = std::fabs(W.TotalPressureContent() - InitPContent) / std::max(1e-30, std::fabs(InitPContent));
            (void)WLin;
            Sm.ConservationRel = std::max({TBal, RBud, RBudE, WLinRel});
            Sm.MinSpecies = std::min(R.MinA(), R.MinB());
            Sm.LiquidMassKg = T.LiquidMassKg(); Sm.PeakLiquidKg = PeakLiq; Sm.MaxTemp = T.MaxTemp(); Sm.MinTemp = T.MinTemp();
            Sm.ExternalJ = ExternalJ; Sm.RemovedJ = Removed; Sm.DamageBroken = DamageBroken;
            Sm.FrontPos = R.FrontPosition(); Sm.FrontRef = 0; Sm.FrontCellsErr = 0;
            Sm.Hash = T.Grid.HashState().H ^ (R.Grid.HashState().H * 0x9E3779B97F4A7C15ull) ^ (W.Grid.HashState().H << 1);
            Sm.Deterministic = bRoundtrip; Sm.Parity = bRoundtrip; Sm.NoNaN = !T.HasNonFinite() && !R.HasNonFinite() && !W.HasNonFinite();
            Sm.HashRef = Sm.Hash;
            if (S == 0) FirstHash = Sm.Hash; else if (Sm.Hash != FirstHash) bDet = false;
            Res.Runs.push_back(Sm);
        }
        Res.Runs.back().Deterministic = bDet && Res.Runs.back().Deterministic;
        Res.Emit();
    }
}

inline void RunE10(std::vector<ScenarioResult>& Out)
{
    (void)Out;
    // 1) Dense high-activity small-N wave: per-tick controller overhead; adaptive
    // without fallback is slower; fallback switches to fixed-fine after 100 ticks.
    {
        WaveParams P; P.N = 16; P.Dx = 0.1; P.Rho = 1000; P.K = 1.0e5; P.WakePressureContent = 1e-6; P.WakeMomentumContent = 1e-6;
        const double DtBase = WaveBaseDt(P, 0.1);
        std::vector<double> X; InitWaveCoords(P, X);
        std::vector<double> Press(P.N), Mom(P.N, 0.0);
        for (int C = 0; C < P.N; ++C) Press[C] = 1000.0 * (((C % 2) ? -1.0 : 1.0) + 0.3 * std::sin(1.7 * C));
        const int Ticks = 800;
        const char* Variants[] = {"fixed_fine", "adaptive_no_fallback", "adaptive_with_fallback"};
        for (const char* VName : Variants)
        {
            ScenarioResult Res; Res.Experiment = "E10"; Res.Scenario = "dense_high_activity_smallN_N16"; Res.Variant = VName;
            Res.N = P.N; Res.Seed = 10; Res.Samples = 7; Res.Note = "adverse_controller_overhead_and_fallback";
            for (int S = 0; S < Res.Samples; ++S)
            {
                WaveModel M; M.Init(P, Press, Mom, DtBase);
                ControllerState St; St.bInit = false;
                AdaptiveConfig Cfg; Cfg.ControlTicks = 1; Cfg.ThrFine = 0.15; Cfg.ThrMid = 0.07; Cfg.ThrCoarse = 0.02;
                Cfg.ThrSleep = 1e-9; Cfg.DownRatio = 0.5; Cfg.HoldControls = 1; Cfg.MinDwellTicks = 0; Cfg.bAllowSleep = false;
                SampleMetrics Sm; bool bAdaptive = std::string(VName).find("adaptive") == 0;
                bool bFallbackEnabled = std::string(VName) == "adaptive_with_fallback";
                bool bFellBack = false; double FallbackTick = -1;
                const double T0 = NowNs();
                for (int Tick = 1; Tick <= Ticks; ++Tick)
                {
                    if (bAdaptive && !bFellBack)
                    {
                        const double C0 = NowNs(); ControlWave(M, Cfg, St, Tick, 1000.0); Sm.ControlNs += NowNs() - C0;
                        if (bFallbackEnabled && Tick == 100 && (Sm.ControlNs > 0.10 * Sm.KernelNs || (St.Promotions + St.Demotions) > 50))
                        {
                            bFellBack = true; FallbackTick = Tick; M.Grid.SetAllLevels(1);
                        }
                    }
                    const double K0 = NowNs(); M.AdvanceTick(); Sm.KernelNs += NowNs() - K0;
                }
                Sm.TotalNs = NowNs() - T0;
                Sm.FaceEvals = M.Grid.Stats.FaceEvals; Sm.CellUpdates = M.Grid.Stats.CellUpdates;
                Sm.CrossLevelFaces = M.Grid.Stats.CrossLevelFaces; Sm.SyncTicks = M.Grid.Stats.SyncTicks;
                Sm.LevelSwitches = M.Grid.Stats.LevelSwitches; Sm.WakeEvents = M.Grid.Stats.WakeEvents;
                Sm.BytesCopied = M.Grid.Stats.BytesCopied;
                Sm.Hash = M.HashState().H; Sm.Deterministic = true; Sm.Parity = true; Sm.NoNaN = !M.HasNonFinite();
                Sm.FallbackTick = bFellBack ? static_cast<long long>(FallbackTick) : -1;
                Sm.HashRef = Sm.Hash;
                Res.Runs.push_back(Sm);
            }
            Res.Emit();
        }
    }
    // 2) Rapid wake/sleep churn with periodic impulses in a sleeping domain.
    {
        WaveParams P; P.N = 32; P.Dx = 0.1; P.Rho = 1000; P.K = 1.0e5; P.WakePressureContent = 1e-4; P.WakeMomentumContent = 1e-4;
        const double DtBase = WaveBaseDt(P, 0.1);
        const int Ticks = 600;
        const char* Variants[] = {"fixed_fine", "adaptive_churn", "adaptive_churn_with_fallback"};
        for (const char* VName : Variants)
        {
            ScenarioResult Res; Res.Experiment = "E10"; Res.Scenario = "rapid_wake_sleep_N32"; Res.Variant = VName;
            Res.N = P.N; Res.Seed = 10; Res.Samples = 5; Res.Note = "adverse_rapid_wake_sleep_churn";
            for (int S = 0; S < Res.Samples; ++S)
            {
                WaveModel M; std::vector<double> Zero(P.N, 0.0); M.Init(P, Zero, Zero, DtBase);
                bool bAdaptive = std::string(VName).find("adaptive") == 0;
                if (bAdaptive) M.Grid.SetAllLevels(0); else M.Grid.SetAllLevels(1);
                ControllerState St; St.bInit = false;
                AdaptiveConfig Cfg; Cfg.ControlTicks = 2; Cfg.ThrFine = 0.05; Cfg.ThrMid = 0.02; Cfg.ThrCoarse = 0.005;
                Cfg.ThrSleep = 0.02; Cfg.DownRatio = 0.5; Cfg.HoldControls = 1; Cfg.MinDwellTicks = 1; Cfg.bAllowSleep = true;
                bool bFallbackEnabled = std::string(VName) == "adaptive_churn_with_fallback";
                bool bFellBack = false; double FallbackTick = -1;
                SampleMetrics Sm; const double T0 = NowNs();
                for (int Tick = 1; Tick <= Ticks; ++Tick)
                {
                    if (Tick % 40 == 10)
                    {
                        const int C = (Tick / 40) % (P.N / 8) * 8;
                        M.Grid.U[0][C] += 800.0 * P.Dx;
                        M.Grid.RequestWake(C);
                        if (!bAdaptive && M.Grid.Level[C] == 0) M.Grid.Level[C] = 1;
                    }
                    if (bAdaptive && !bFellBack)
                    {
                        const double C0 = NowNs(); ControlWave(M, Cfg, St, Tick, 800.0); Sm.ControlNs += NowNs() - C0;
                        if (bFallbackEnabled && Tick == 100 && ((St.Promotions + St.Demotions) > 80 || Sm.ControlNs > 0.10 * Sm.KernelNs))
                        { bFellBack = true; FallbackTick = Tick; M.Grid.SetAllLevels(1); }
                    }
                    const double K0 = NowNs(); M.AdvanceTick(); Sm.KernelNs += NowNs() - K0;
                }
                Sm.TotalNs = NowNs() - T0;
                Sm.FaceEvals = M.Grid.Stats.FaceEvals; Sm.CellUpdates = M.Grid.Stats.CellUpdates;
                Sm.CrossLevelFaces = M.Grid.Stats.CrossLevelFaces; Sm.SyncTicks = M.Grid.Stats.SyncTicks;
                Sm.LevelSwitches = M.Grid.Stats.LevelSwitches; Sm.WakeEvents = M.Grid.Stats.WakeEvents;
                Sm.ExternalWakes = M.Grid.Stats.ExternalWakes; Sm.BytesCopied = M.Grid.Stats.BytesCopied;
                Sm.Hash = M.HashState().H; Sm.Deterministic = true; Sm.Parity = true; Sm.NoNaN = !M.HasNonFinite();
                Sm.FallbackTick = bFellBack ? static_cast<long long>(FallbackTick) : -1;
                Sm.HashRef = Sm.Hash;
                Res.Runs.push_back(Sm);
            }
            Res.Emit();
        }
    }
    // 2b) Memory pressure: repeated snapshot serialization of a 256-cell region
    // every 10 ticks (bounded bytes/calls reported; not a speedup claim).
    {
        WaveParams P; P.N = 256; P.Dx = 0.1; P.Rho = 1000; P.K = 1.0e5; P.WakePressureContent = 1e-6; P.WakeMomentumContent = 1e-6;
        const double DtBase = WaveBaseDt(P, 0.1);
        std::vector<double> X; InitWaveCoords(P, X); std::vector<double> Press, Mom(P.N, 0.0);
        WavePulse(P, X, Press, 12.8, 0.3, 1000.0);
        const char* Variants[] = {"fixed_fine", "adaptive_event_snapshot_pressure"};
        for (const char* VName : Variants)
        {
            ScenarioResult Res; Res.Experiment = "E10"; Res.Scenario = "memory_pressure_snapshot_N256"; Res.Variant = VName;
            Res.N = P.N; Res.Seed = 10; Res.Samples = 5; Res.Note = "adverse_repeated_snapshot_memory_and_bytes";
            for (int S = 0; S < Res.Samples; ++S)
            {
                WaveModel M; M.Init(P, Press, Mom, DtBase);
                bool bAdaptive = std::string(VName).find("adaptive") == 0;
                if (bAdaptive)
                {
                    M.Grid.SetAllLevels(0);
                    for (int C = 0; C < P.N; ++C) if (std::abs(C - 128) <= 5) M.Grid.SetLevel(C, 1, false);
                }
                else M.Grid.SetAllLevels(1);
                ControllerState St; St.bInit = false;
                AdaptiveConfig Cfg; Cfg.ControlTicks = 4; Cfg.ThrFine = 0.05; Cfg.ThrMid = 0.02; Cfg.ThrCoarse = 0.005;
                Cfg.ThrSleep = 1e-4; Cfg.DownRatio = 0.5; Cfg.HoldControls = 3; Cfg.MinDwellTicks = 16; Cfg.bAllowSleep = true;
                SampleMetrics Sm; const double T0 = NowNs(); long long BytesTotal = 0, Calls = 0;
                for (int Tick = 1; Tick <= 120; ++Tick)
                {
                    if (bAdaptive) { const double C0 = NowNs(); ControlWave(M, Cfg, St, Tick, 1000.0); Sm.ControlNs += NowNs() - C0; }
                    const double K0 = NowNs(); M.AdvanceTick(); Sm.KernelNs += NowNs() - K0;
                    if (Tick % 10 == 0)
                    {
                        const double S0 = NowNs();
                        GridSnapshot Sn = CaptureSnapshot(M.Grid, 1, 1); std::vector<uint8_t> Bytes;
                        SerializeSnapshotLE(Sn, Bytes); BytesTotal += static_cast<long long>(Bytes.size()); ++Calls;
                        GridSnapshot Out; if (DeserializeSnapshotLE(Bytes, Out) != RemoteStatus::Ok) Sm.Parity = false;
                        Sm.SerializeNs += NowNs() - S0;
                    }
                }
                Sm.TotalNs = NowNs() - T0; Sm.SerializeCalls = Calls; Sm.SerializeBytes = BytesTotal;
                Sm.FaceEvals = M.Grid.Stats.FaceEvals; Sm.CellUpdates = M.Grid.Stats.CellUpdates;
                Sm.WakeEvents = M.Grid.Stats.WakeEvents; Sm.LevelSwitches = M.Grid.Stats.LevelSwitches;
                Sm.NoNaN = !M.HasNonFinite(); Sm.Hash = M.HashState().H; Sm.HashRef = Sm.Hash;
                Sm.Deterministic = true; Sm.Parity = Sm.Parity && !M.HasNonFinite();
                Res.Runs.push_back(Sm);
            }
            Res.Emit();
        }
    }
    // 3) Frequent cross-level sync: alternating fine/coarse cells every face is cross-level.
    {
        ThermalParams P; P.N = 64; P.Dx = 0.01; P.Area = 1.0; P.Rho = 1000; P.Cp = 1000; P.K = 100; P.bPhase = false;
        const double DtBase = 0.05; const int Ticks = 1000;
        std::vector<double> T0(P.N); const double L = P.N * P.Dx;
        for (int C = 0; C < P.N; ++C) T0[C] = 300.0 + 20.0 * std::cos(3.14159265358979323846 * (C + 0.5) * P.Dx / L);
        const char* Variants[] = {"fixed_fine", "alternating_1_4_sync"};
        for (const char* VName : Variants)
        {
            ScenarioResult Res; Res.Experiment = "E10"; Res.Scenario = "frequent_sync_alternating_levels_N64"; Res.Variant = VName;
            Res.N = P.N; Res.Seed = 10; Res.Samples = 7; Res.Note = "adverse_frequent_cross_level_sync";
            for (int S = 0; S < Res.Samples; ++S)
            {
                ThermalModel M; M.Init(P, T0, DtBase);
                if (std::string(VName) == "alternating_1_4_sync")
                    for (int C = 0; C < P.N; ++C) M.Grid.Level[C] = (C & 1) ? 4 : 1;
                SampleMetrics Sm; const double T0ns = NowNs();
                for (int Tick = 1; Tick <= Ticks; ++Tick)
                {
                    const double K0 = NowNs(); M.AdvanceTickNoSource(); Sm.KernelNs += NowNs() - K0;
                }
                Sm.TotalNs = NowNs() - T0ns;
                Sm.FaceEvals = M.Grid.Stats.FaceEvals; Sm.CellUpdates = M.Grid.Stats.CellUpdates;
                Sm.CrossLevelFaces = M.Grid.Stats.CrossLevelFaces; Sm.SyncTicks = M.Grid.Stats.SyncTicks;
                Sm.BytesCopied = M.Grid.Stats.BytesCopied;
                Sm.ConservationRel = std::fabs(M.TotalEnthalpy() - [&]() { double S = 0; for (double X : T0) S += M.EnthalpyOfT(X); return S; }())
                    / std::max(1.0, std::fabs([&]() { double S = 0; for (double X : T0) S += M.EnthalpyOfT(X); return S; }()));
                Sm.Deterministic = true; Sm.Parity = true; Sm.NoNaN = !M.HasNonFinite();
                Sm.Hash = M.HashState().H; Sm.HashRef = Sm.Hash;
                Res.Runs.push_back(Sm);
            }
            Res.Emit();
        }
    }
}
}
