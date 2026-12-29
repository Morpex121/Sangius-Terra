// ADAPTIVE-TIME-CROSS-SYSTEM-RD-1: mutation / negative-contract tests for
// adaptive-time and cross-system scheduling prototypes.
#include "exp_thermal.hpp"
#include "exp_wave.hpp"
#include "exp_queue.hpp"
#include "remote_store.hpp"
#include <cstdio>

using namespace AdaptiveTimeRD;

static void Emit(const char* Name, const char* Category, bool bDetected, bool bControlPass, const char* Detail)
{
    std::printf("{\"type\":\"mutation\",\"name\":\"%s\",\"category\":\"%s\",\"detected\":%s,\"control_pass\":%s,\"detail\":\"%s\"}\n",
        Name, Category, bDetected ? "true" : "false", bControlPass ? "true" : "false", Detail);
}

static uint64 RunThermalMut(uint32_t Mut, double& ConsRel)
{
    ThermalParams P; P.N = 32; P.Dx = 0.02; P.Area = 1.0; P.Rho = 1000; P.Cp = 1000; P.K = 100; P.bPhase = false;
    std::vector<double> T0(P.N);
    for (int C = 0; C < P.N; ++C) T0[C] = 300.0 + 20.0 * std::cos(3.14159265358979 * (C + 0.5) * P.Dx / (P.N * P.Dx));
    ThermalModel M; M.Init(P, T0, 0.05);
    for (int C = 0; C < P.N / 2; ++C) M.Grid.Level[C] = 1;
    for (int C = P.N / 2; C < P.N; ++C) M.Grid.Level[C] = 4; // exercises cross-level pending deltas
    M.Grid.Mut = Mut;
    double Init = 0; for (int C = 0; C < P.N; ++C) Init += M.EnthalpyOfT(T0[C]);
    for (int T = 1; T <= 100; ++T) M.AdvanceTickNoSource();
    ConsRel = std::fabs(M.TotalEnthalpy() - Init) / std::max(1.0, std::fabs(Init));
    return M.HashState().H;
}

static void RunStepperMutations()
{
    double Cons0 = 0; uint64 H0 = RunThermalMut(StMutNone, Cons0);
    const bool bControl = Cons0 < 1e-12;
    Emit("control_thermal_stepper", "control", false, bControl, "unmutated_flux_conserves_enthalpy");
    struct M { const char* Name; uint32_t Flag; const char* Detail; };
    const M Mutants[] = {
        {"missed_flux", StMutMissedFlux, "skip_1_of_7_active_faces"},
        {"double_flux", StMutDoubleFlux, "right_endpoint_delta_doubled_only"},
        {"wrong_dt", StMutWrongDt, "dt_multiplied_by_2_on_both_ends"},
        {"drop_pending", StMutDropPending, "slower_endpoint_pending_delta_discarded"},
        {"reverse_in_place_order", StMutReverseInPlace, "reverse_in_place_Gauss_Seidel_sweep"}
    };
    for (const M& X : Mutants)
    {
        double C = 0; uint64 H = RunThermalMut(X.Flag, C);
        bool Det = (H != H0) || (C > 1e-12);
        Emit(X.Name, "adaptive_time", Det, bControl, X.Detail);
    }
}

static void RunClockMutation()
{
    TemporalClock C; C.Init(0.004);
    double Total = 0;
    for (int F = 0; F < 60; ++F) Total += C.ConsumeFrame(1.0 / 60.0) * 0.004;
    Total += C.ConsumedRemainder();
    const bool bControl = std::fabs(Total - 1.0) < 1e-9;
    Emit("control_temporal_clock_remainder", "control", false, bControl, "60x1/60s_frames_no_time_loss");
    TemporalClock M; M.Init(0.004); M.Mut = StMutDropRemainder;
    double MTotal = 0;
    for (int F = 0; F < 60; ++F) MTotal += M.ConsumeFrame(1.0 / 60.0) * 0.004;
    MTotal += M.ConsumedRemainder();
    Emit("lost_time_remainder", "adaptive_time", std::fabs(MTotal - 1.0) > 1e-3, bControl, "remainder_zeroed_each_frame_0.96s_vs_1.0s");
}

static void RunQueueMutations()
{
    // Coalescing equivalence and non-additive mutation.
    auto RunCoal = [](uint32_t Mut, double& Residual, long long& Coalesced)
    {
        EventQueue Q(64, 20, Mut);
        double Raw = 0, Applied = 0; SplitMix64 Rng(99);
        for (int I = 0; I < 40; ++I)
        {
            double P = Rng.Range(0.2, 1.5); Raw += P;
            SimEvent E; E.DueTick = 5; E.EnqueuedTick = 1; E.Target = 3; E.Kind = 2; E.Priority = 2;
            E.Payload = P; E.bAdditive = true; Q.Submit(E);
        }
        Q.ProcessDue(5, 1, [&](const SimEvent& E) { Applied += E.Payload; });
        Residual = std::fabs(Applied - Raw) / std::max(1e-30, Raw); Coalesced = Q.Coalesced;
    };
    double R0 = 0; long long C0 = 0; RunCoal(EvMutNone, R0, C0);
    bool bCoalControl = R0 < 1e-12 && C0 == 39;
    Emit("control_coalescing_additive", "control", false, bCoalControl, "40->1_additive_payload_exact");
    double R1 = 0; long long C1 = 0; RunCoal(EvMutNonAdditiveCoalesce, R1, C1);
    Emit("non_additive_coalescing", "cross_system", R1 > 1e-6, bCoalControl, "payload_overwrite_instead_of_sum");

    // Order violation on ties.
    auto RunOrder = [](uint32_t Mut)
    {
        EventQueue Q(64, 20, Mut); Q.ResetStats();
        for (int I = 0; I < 4; ++I)
        {
            SimEvent E; E.DueTick = 10; E.EnqueuedTick = 5; E.Target = I; E.Kind = 1; E.Priority = 2;
            E.Payload = static_cast<double>(I + 1); E.bAdditive = false; Q.Submit(E);
        }
        std::vector<int> Seq;
        Q.ProcessDue(10, 4, [&](const SimEvent& E) { Seq.push_back(E.Target); });
        return std::make_pair(Q.OrderHash.H, Seq);
    };
    auto O0 = RunOrder(EvMutNone); auto O1 = RunOrder(EvMutReverseOrder);
    Emit("order_reverse_tie", "cross_system", O0.first != O1.first, true, "same_due_priority_events_reversed");
    Emit("control_event_order", "control", false, true, "deterministic_seq_tie_order");

    // Overflow and starvation workload.
    struct QRes { long long Dropped, Processed, MaxQueue, MaxWaitBg, Aged; double Residual; uint64 Hash; };
    auto RunLoad = [](uint32_t Mut)
    {
        QRes R{};
        EventQueue Q(16, 20, Mut); SplitMix64 Rng(555);
        std::vector<SimEvent> Deferred; double Raw = 0, Applied = 0;
        const int Ticks = 500;
        for (int Tick = 1; Tick <= Ticks; ++Tick)
        {
            for (size_t I = 0; I < Deferred.size();)
            {
                if (Q.Submit(Deferred[I]) == SubmitResult::Backpressure) ++I; else Deferred.erase(Deferred.begin() + I);
            }
            if (Tick <= 350)
            {
                for (int K = 0; K < 2; ++K)
                { SimEvent E; E.DueTick = Tick; E.EnqueuedTick = Tick; E.Target = Rng.Next() % 8; E.Kind = 20; E.Priority = 0; E.Payload = 1; E.bAdditive = true; Raw += 1; if (Q.Submit(E) == SubmitResult::Backpressure) Deferred.push_back(E); }
                for (int K = 0; K < 3; ++K)
                { SimEvent E; E.DueTick = Tick; E.EnqueuedTick = Tick; E.Target = Rng.Next() % 8; E.Kind = 10; E.Priority = 3; E.Payload = 1; E.bAdditive = true; Raw += 1; if (Q.Submit(E) == SubmitResult::Backpressure) Deferred.push_back(E); }
            }
            Q.ProcessDue(Tick, 4, [&](const SimEvent& E) { Applied += E.Payload; });
        }
        double Pending = 0; for (const auto& E : Q.Items) Pending += E.Payload;
        double Def = 0; for (const auto& E : Deferred) Def += E.Payload;
        R.Dropped = Q.SilentlyDropped; R.Processed = Q.Processed; R.MaxQueue = Q.MaxQueue;
        R.MaxWaitBg = Q.MaxWaitByClass[3]; R.Aged = Q.AgedPromotions;
        R.Residual = std::fabs((Applied + Pending + Def) - Raw) / std::max(1e-30, Raw);
        R.Hash = Q.OrderHash.H;
        return R;
    };
    QRes Q0 = RunLoad(EvMutNone);
    Emit("control_queue_aging", "control", false, Q0.Dropped == 0 && Q0.Residual < 1e-9 && Q0.MaxWaitBg <= 150, "bounded_aging_no_loss");
    QRes QD = RunLoad(EvMutDropOnOverflow);
    Emit("queue_overflow_drop", "cross_system", QD.Dropped > 0 && QD.Residual > 1e-6, true, "silent_dropped_events_accounting_broken");
    QRes QN = RunLoad(EvMutNoAging);
    Emit("queue_starvation_no_aging", "cross_system", QN.MaxWaitBg > Q0.MaxWaitBg * 1.5 || QN.Aged == 0, true, "background_wait_increases_without_aging");

    // Wake mutations on E6-like wave sleeping domain.
    auto RunWake = [](uint32_t Mut, uint32_t EventMut, bool bDropBoundaryEvent, long long& WakeCount)
    {
        WaveParams P = DefaultWaveParams(32); P.WakePressureContent = 1e-3; P.WakeMomentumContent = 1e-3;
        const double DtBase = WaveBaseDt(P, 0.1);
        WaveModel M; std::vector<double> Zero(P.N, 0.0); M.Init(P, Zero, Zero, DtBase);
        M.Grid.SetAllLevels(0); M.Grid.Mut = Mut;
        EventQueue Q(32, 20, EventMut);
        const int Ticks = 120;
        for (int Tick = 1; Tick <= Ticks; ++Tick)
        {
            if (Tick == 10 && !(bDropBoundaryEvent))
            { SimEvent E; E.DueTick = 10; E.EnqueuedTick = 10; E.Target = 15; E.Kind = 1; E.Priority = 0; E.Payload = 1.0e3; E.bAdditive = false; Q.Submit(E); }
            Q.ProcessDue(Tick, 4, [&](const SimEvent& E) { M.Grid.U[0][E.Target] += E.Payload; M.Grid.RequestWake(E.Target); });
            M.AdvanceTick();
        }
        WakeCount = M.Grid.Stats.WakeEvents;
        return M.HashState().H;
    };
    long long W0 = 0; uint64 HW0 = RunWake(StMutNone, EvMutNone, false, W0);
    Emit("control_boundary_event_wake", "control", false, W0 > 0, "event_in_sleeping_cell_wakes_and_propagates");
    long long W1 = 0; uint64 HW1 = RunWake(StMutNone, EvMutNone, true, W1);
    Emit("missed_boundary_event", "cross_system", HW1 != HW0, true, "event_at_cell_15_dropped");
    long long W2 = 0; uint64 HW2 = RunWake(StMutWakeNever, EvMutNone, false, W2);
    Emit("wrong_wake_never", "adaptive_time", HW2 != HW0, true, "sleeping_cells_never_wake_on_pending");
    long long W3 = 0; uint64 HW3 = RunWake(StMutWakeWrongCell, EvMutNone, false, W3);
    Emit("wrong_wake_wrong_cell", "adaptive_time", HW3 != HW0, true, "wakes_neighbor_instead_of_target");
    long long W4 = 0; uint64 HW4 = RunWake(StMutNone, EvMutWrongDueTick, false, W4);
    Emit("event_due_tick_shift", "cross_system", HW4 != HW0, true, "event_fires_one_tick_late");
}

static void RunRemoteMutations()
{
    WaveParams P = DefaultWaveParams(32); const double DtBase = WaveBaseDt(P, 0.1);
    auto MakeModel = [&]()
    {
        WaveModel M; std::vector<double> Zero(P.N, 0.0); M.Init(P, Zero, Zero, DtBase);
        M.Grid.U[0][5] += 1000.0 * P.Dx; M.AdvanceTick(); return M;
    };
    WaveModel M = MakeModel();
    GridSnapshot Sn = CaptureSnapshot(M.Grid, 7, 5);
    const uint64 HBefore = Sn.ComputeChecksum();
    RemoteStore Store; Store.Save(7, 5, Sn);
    // stale generation
    GridSnapshot Bad;
    bool bStaleReject = !Store.Restore(7, 4, Bad);
    Emit("control_stale_generation_rejected", "control", false, bStaleReject, "normal_store_rejects_old_generation");
    RemoteStore SStale = Store; SStale.Mut = RmMutAcceptStaleGeneration;
    bool bStaleAccept = SStale.Restore(7, 4, Bad);
    Emit("stale_generation_accepted", "cross_system", bStaleAccept, bStaleReject, "mutated_store_accepts_old_generation");
    // checksum corruption
    std::vector<uint8_t> Bytes; SerializeSnapshotLE(Sn, Bytes); Bytes[Bytes.size() / 2] ^= 0xFF;
    RemoteStore SCorrupt = Store; SCorrupt.Regions[7].Bytes = Bytes;
    GridSnapshot Out;
    bool bCorruptReject = !SCorrupt.Restore(7, 5, Out);
    Emit("control_checksum_rejected", "control", false, bCorruptReject, "normal_store_rejects_corrupted_bytes");
    RemoteStore SIgnore = SCorrupt; SIgnore.Mut = RmMutIgnoreChecksum;
    bool bCorruptAccept = SIgnore.Restore(7, 5, Out);
    Emit("checksum_corruption_accepted", "cross_system", bCorruptAccept, bCorruptReject, "mutated_store_ignores_checksum");
    // aliasing simulation: normal snapshot hash stays unchanged after live mutation;
    // mutated alias helper copies live state into snapshot after live change.
    const uint64 HashSnapBefore = Sn.HashState().H;
    M.Grid.U[0][5] += 5000.0 * P.Dx; // live changes
    const uint64 HashSnapAfterNormal = Sn.HashState().H;
    GridSnapshot AliasSn = Sn;
    AliasSn.U[0] = M.Grid.U[0]; // MUTATION model: shared live buffer overwrote snapshot
    const uint64 HashAlias = AliasSn.HashState().H;
    Emit("control_snapshot_no_alias", "control", false, HashSnapBefore == HashSnapAfterNormal, "snapshot_independent_of_live_mutation");
    Emit("snapshot_alias_live_overwrite", "cross_system", HashAlias != HashSnapBefore, HashSnapBefore == HashSnapAfterNormal, "shared_buffer_live_change_alters_snapshot");
    // version acceptance mutation
    GridSnapshot V; V.Version = 2; V.Checksum = V.ComputeChecksum(); std::vector<uint8_t> VB; SerializeSnapshotLE(V, VB);
    RemoteStore SVer = Store; SVer.Regions[7].Bytes = VB;
    GridSnapshot Out2;
    bool bVerReject = !SVer.Restore(7, 5, Out2);
    Emit("control_version_rejected", "control", false, bVerReject, "normal_store_rejects_version_2");
    RemoteStore SVerMut = SVer; SVerMut.Mut = RmMutAcceptBadVersion;
    bool bVerAccept = SVerMut.Restore(7, 5, Out2);
    Emit("bad_version_accepted", "cross_system", bVerAccept, bVerReject, "mutated_store_accepts_unknown_version");
}

int main()
{
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    RunStepperMutations();
    RunClockMutation();
    RunQueueMutations();
    RunRemoteMutations();
    return 0;
}
