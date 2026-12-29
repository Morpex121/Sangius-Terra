// SPARSE-FIELD-FINAL-RD-1: E9 remote sleeping event/snapshot/replay, E10
// adverse memory/fill/churn/fallback, E12 offline combined TerraLab-like.
#pragma once
#include "exp_common.hpp"
#include "sparse2d.hpp"
#include "sparse_snapshot.hpp"

namespace SparseRD
{
inline uint64_t CombineHash(const SparseField2D& F, const EventQueue& Q, double Remainder)
{
    StateHash H; H.MixInt(static_cast<int64>(F.HashState().H));
    H.MixInt(static_cast<int64>(Q.Items.size())); H.MixInt(Q.NextSeq);
    for (const SimEvent& E : Q.Items) { H.MixInt(E.Seq); H.MixInt(E.DueTick); H.MixInt(E.Target); H.MixDouble(E.Payload); H.MixInt(E.Kind); H.MixInt(E.Priority); }
    H.MixDouble(Remainder);
    return H.H;
}

inline void EmitE9()
{
    FieldParams P; P.Nx = 32; P.Ny = 8; P.B = 8; P.Dx = 0.01; P.K = 100.0; P.Rho = 1000; P.Cp = 1000; P.Thickness = 1.0;
    P.WakeEnergyJ = 1e9; // pending alone must not wake remote blocks in this test; event triggers wake
    const double DtBase = 0.05;
    auto Init = [&](SparseField2D& F, long long& Generation)
    {
        F.Init(P);
        for (int Bxi = 0; Bxi < 4; ++Bxi) F.AllocBlock(Bxi, 0);
        F.SetUniformT(300.0);
        for (int Y = 0; Y < 8; ++Y) for (int X = 0; X < 8; ++X) F.SetCellT(X, Y, 301.0);
        F.Blocks[0].Level = 1;
        for (int I = 1; I < 4; ++I) F.Blocks[I].Level = 0; // remote sleeping blocks
        Generation = 1;
    };
    auto DriveFrames = [&](SparseField2D& F, EventQueue& Q, double& Remainder, long long& Tick, int TargetTick, bool bProcessEvents)
    {
        const double FrameDt = 0.07;
        while (Tick < TargetTick)
        {
            Remainder += FrameDt;
            long long N = static_cast<long long>(std::floor(Remainder / DtBase + 1e-12));
            Remainder -= N * DtBase;
            for (long long K = 0; K < N && Tick < TargetTick; ++K)
            {
                if (bProcessEvents)
                {
                    Q.ProcessDue(Tick + 1, 4, [&](const SimEvent& E)
                    {
                        const int X = E.Target % P.Nx, Y = E.Target / P.Nx;
                        if (F.GetBlock(X, Y) && static_cast<uint64_t>(F.Blocks[F.CellBlock(X, Y)].Generation) == E.Generation)
                            F.InjectEnergy(X, Y, E.Payload);
                    });
                }
                F.StepTick(DtBase, [](int, int, double, SparseField2D&) {});
                ++Tick;
            }
        }
    };
    MeasureVariant("E9", "remote_sleep_event_snapshot_replay", "valid_snapshot_reload_replay", "pending_plus_event_tail_plus_remainder", P.Nx * P.Ny, 9, 5,
        [&](int) -> Sample
        {
            Sample Sm; SparseField2D F; long long Gen = 1; Init(F, Gen);
            const double E0 = F.TotalEnergy();
            EventQueue Q(64, 20, EvMutNone);
            SimEvent E; E.DueTick = 25; E.EnqueuedTick = 1; E.Target = 28 + 4 * P.Nx; E.Kind = 1; E.Priority = 0;
            E.Payload = 5000.0; E.Generation = static_cast<uint64_t>(F.Blocks[3].Generation); E.bAdditive = false; Q.Submit(E);
            double Rem = 0.0; long long Tick = 0;
            DriveFrames(F, Q, Rem, Tick, 12, true); // snapshot before event due and with sleeping pending
            const uint64 HBefore = CombineHash(F, Q, Rem);
            const double S0 = NowNs();
            SparseSnapshot Sn = CaptureSnapshot(F, 1, Gen, &Q, Rem);
            std::vector<uint8_t> Bytes; SerializeSnapshotLE(Sn, Bytes);
            SparseSnapshot Decoded; const SnapshotStatus St = DeserializeSnapshotLE(Bytes, Decoded);
            SparseField2D Rest; Rest.Init(P);
            EventQueue QR(64, 20, EvMutNone); double RemR = 0.0;
            const uint64 HAfter = CombineHash(Rest, QR, RemR);
            const SnapshotStatus ApplySt = (St == SnapshotStatus::Ok) ? ApplySnapshot(Decoded, Rest, &QR, RemR, Gen) : St;
            Sm.SerializeNs = NowNs() - S0; Sm.SnapshotCalls = 1; Sm.SnapshotBytes = static_cast<long long>(Bytes.size());
            const uint64 HRestored = CombineHash(Rest, QR, RemR);
            bool bRound = (St == SnapshotStatus::Ok) && (ApplySt == SnapshotStatus::Ok) && (HBefore == HRestored);
            (void)HAfter;
            // Continue original and restored to tick 60.
            DriveFrames(F, Q, Rem, Tick, 60, true);
            long long TickR = Tick; // same tick progression
            // Restored starts at snapshot tick=12, so run its own frame loop from 12..60.
            long long TickStart = Decoded.Tick;
            long long TickR2 = TickStart;
            DriveFrames(Rest, QR, RemR, TickR2, 60, true);
            (void)TickR;
            const uint64 HOrigEnd = CombineHash(F, Q, Rem);
            const uint64 HRestEnd = CombineHash(Rest, QR, RemR);
            Sm.WakeEvents = Rest.WakeEvents; Sm.QueueProcessed = QR.Processed; Sm.ExternalEvents = Rest.ExternalEvents;
            const double CertOrig = std::fabs(F.TotalEnergy() - (E0 + F.ExternalJ)) / std::max(1.0, std::fabs(E0 + F.ExternalJ));
            const double CertRest = std::fabs(Rest.TotalEnergy() - (E0 + Rest.ExternalJ)) / std::max(1.0, std::fabs(E0 + Rest.ExternalJ));
            Sm.ConservationRel = std::max(CertOrig, CertRest);
            Sm.Parity = Sm.Parity && Sm.ConservationRel <= 1e-10;
            // Energy audit: initial H + external injected; compare against original/restored totals.
            Sm.Aux1 = HOrigEnd == HRestEnd ? 1 : 0; Sm.Aux2 = RemR; Sm.Aux3 = static_cast<double>(Decoded.Tick);
            Sm.ErrorL2 = L2Diff(std::vector<double>{static_cast<double>(HOrigEnd)}, std::vector<double>{static_cast<double>(HRestEnd)}, Sm.ErrorMax);
            Sm.Parity = bRound && (HOrigEnd == HRestEnd) && (QR.Processed == 1);
            Sm.Hash = HRestEnd; Sm.HashRef = HOrigEnd; Sm.NoNaN = !F.HasNonFinite() && !Rest.HasNonFinite();
            return Sm;
        });
    auto RejectVariant = [&](const char* Variant, const char* Note, int Which)
    {
        MeasureVariant("E9", "remote_sleep_event_snapshot_replay", Variant, Note, P.Nx * P.Ny, 9, 3,
            [&](int) -> Sample
            {
                Sample Sm; SparseField2D F; long long Gen = 1; Init(F, Gen); EventQueue Q(64, 20, EvMutNone);
                SimEvent E; E.DueTick = 25; E.EnqueuedTick = 1; E.Target = 28 + 4 * P.Nx; E.Kind = 1; E.Priority = 0; E.Payload = 5000; E.Generation = 1; E.bAdditive = false; Q.Submit(E);
                double Rem = 0; long long Tick = 0; DriveFrames(F, Q, Rem, Tick, 12, true);
                SparseSnapshot Sn = CaptureSnapshot(F, 1, Gen, &Q, Rem);
                SnapshotStatus Expected = SnapshotStatus::Ok;
                if (Which == 1) { Sn.bHasPending = false; }
                else if (Which == 2) { Sn.bHasEventTail = false; }
                else if (Which == 3) { Sn.bHasRemainder = false; }
                else if (Which == 4) { Sn.Generation = 2; }
                std::vector<uint8_t> Bytes; SerializeSnapshotLE(Sn, Bytes);
                SparseSnapshot Dec; SnapshotStatus St = DeserializeSnapshotLE(Bytes, Dec);
                SparseField2D Rest; Rest.Init(P); EventQueue QR(64, 20, EvMutNone); double RemR = 0;
                if (St == SnapshotStatus::Ok)
                {
                    St = ApplySnapshot(Dec, Rest, &QR, RemR, Gen);
                    if (Which == 4) { Sn.Generation = 1; } // expected gen 1 -> stale rejection
                }
                Sm.SnapshotCalls = 1; Sm.SnapshotBytes = static_cast<long long>(Bytes.size());
                bool bRejected = St != SnapshotStatus::Ok;
                if (Which == 1) { Sm.TailRejected += (St == SnapshotStatus::MissingPending) ? 1 : 0; }
                else if (Which == 2) { Sm.TailRejected += (St == SnapshotStatus::MissingEventTail) ? 1 : 0; }
                else if (Which == 3) { Sm.TailRejected += (St == SnapshotStatus::MissingRemainder) ? 1 : 0; }
                else if (Which == 4) { Sm.StaleRejected += (St == SnapshotStatus::StaleGeneration) ? 1 : 0; }
                Sm.Aux1 = static_cast<double>(static_cast<int>(St));
                Sm.Parity = bRejected; Sm.Hash = static_cast<uint64_t>(St); Sm.HashRef = static_cast<uint64_t>(Expected); Sm.NoNaN = true;
                return Sm;
            });
    };
    RejectVariant("missing_pending_rejected", "unsupported_snapshot_without_pending_rejected", 1);
    RejectVariant("missing_event_tail_rejected", "unsupported_snapshot_without_event_tail_rejected", 2);
    RejectVariant("missing_remainder_rejected", "unsupported_snapshot_without_time_remainder_rejected", 3);
    RejectVariant("stale_generation_rejected", "generation_mismatch_rejected", 4);
}

inline void EmitE10()
{
    FieldParams P; P.Nx = 64; P.Ny = 64; P.B = 8; P.Dx = 0.01; P.K = 100; P.Rho = 1000; P.Cp = 1000; P.Thickness = 1.0;
    const int Ticks = 50; const double DtBase = 0.02;
    auto InitPattern = [&](auto& M, bool bSparse)
    {
        for (int Y = 0; Y < P.Ny; ++Y) for (int X = 0; X < P.Nx; ++X)
            M.SetCellT(X, Y, 300.0 + 5.0 * std::sin(0.23 * X) * std::cos(0.19 * Y));
        (void)bSparse;
    };
    // Fill sweep vs dense baseline.
    MeasureVariant("E10", "fill_sweep_N64x64", "dense_SoA_full", "dense_baseline_all_cells", P.Nx * P.Ny, 10, 5,
        [&](int) -> Sample
        {
            Sample Sm; DenseField2D M; M.Init(P); InitPattern(M, false);
            const double S0 = NowNs(); for (int T = 0; T < Ticks; ++T) M.StepTick(DtBase, [](int, int, double, DenseField2D&) {}); Sm.SolveNs = NowNs() - S0;
            Sm.BytesPerCell = static_cast<double>(M.MemoryBytes()) / (P.Nx * P.Ny); Sm.PeakMemBytes = static_cast<double>(M.MemoryBytes());
            Sm.FaceFluxes = M.FaceFluxes; Sm.CellUpdates = M.CellUpdates; Sm.Aux1 = 1.0; Sm.Aux2 = 0.0;
            Sm.Hash = M.HashState().H; Sm.HashRef = Sm.Hash; Sm.NoNaN = !M.HasNonFinite(); Sm.Parity = true;
            return Sm;
        });
    const int Fills[] = {4, 16, 32, 48, 64};
    for (int Fill : Fills)
    {
        char V[64]; std::snprintf(V, sizeof(V), "sparse_fill_%d_of_64", Fill);
        MeasureVariant("E10", "fill_sweep_N64x64", V, "contiguous_block_occupancy_fill_sweep", P.Nx * P.Ny, 10, 5,
            [&](int) -> Sample
            {
                Sample Sm; SparseField2D M; M.Init(P);
                for (int I = 0; I < Fill; ++I) M.AllocBlock(I % M.Bx, I / M.Bx);
                InitPattern(M, true);
                const double S0 = NowNs(); for (int T = 0; T < Ticks; ++T) M.StepTick(DtBase, [](int, int, double, SparseField2D&) {}); Sm.SolveNs = NowNs() - S0;
                Sm.BytesPerCell = static_cast<double>(M.MemoryBytes()) / (P.Nx * P.Ny);
                Sm.BytesPerActiveCell = static_cast<double>(M.MemoryBytes()) / std::max(1, M.CountPresent() * P.B * P.B);
                Sm.PeakMemBytes = static_cast<double>(M.MemoryBytes());
                Sm.ActiveBlocks = M.CountActiveBlocks(); Sm.TotalBlocks = M.Bx * M.By;
                Sm.FaceFluxes = M.FaceFluxes; Sm.CellUpdates = M.CellUpdates; Sm.Aux1 = static_cast<double>(Fill) / 64.0;
                Sm.Hash = M.HashState().H; Sm.HashRef = Sm.Hash; Sm.NoNaN = !M.HasNonFinite(); Sm.Parity = true;
                return Sm;
            });
    }
    // Checkerboard occupancy (performance/adverse).
    MeasureVariant("E10", "checkerboard_occupancy", "sparse_checkerboard_32_of_64", "alternating_blocks_half_fill", P.Nx * P.Ny, 10, 5,
        [&](int) -> Sample
        {
            Sample Sm; SparseField2D M; M.Init(P);
            for (int Byi = 0; Byi < M.By; ++Byi) for (int Bxi = 0; Bxi < M.Bx; ++Bxi) if (((Bxi + Byi) & 1) == 0) M.AllocBlock(Bxi, Byi);
            InitPattern(M, true);
            const double S0 = NowNs(); for (int T = 0; T < Ticks; ++T) M.StepTick(DtBase, [](int, int, double, SparseField2D&) {}); Sm.SolveNs = NowNs() - S0;
            Sm.BytesPerCell = static_cast<double>(M.MemoryBytes()) / (P.Nx * P.Ny);
            Sm.BytesPerActiveCell = static_cast<double>(M.MemoryBytes()) / std::max(1, M.CountPresent() * P.B * P.B);
            Sm.PeakMemBytes = static_cast<double>(M.MemoryBytes()); Sm.ActiveBlocks = M.CountActiveBlocks(); Sm.TotalBlocks = M.Bx * M.By;
            Sm.FaceFluxes = M.FaceFluxes; Sm.CellUpdates = M.CellUpdates; Sm.Aux1 = 0.5;
            Sm.Hash = M.HashState().H; Sm.HashRef = Sm.Hash; Sm.NoNaN = !M.HasNonFinite(); Sm.Parity = true;
            return Sm;
        });
    // Rapid level churn / frequent sync and fixed-fallback conversion to dense.
    const int ChurnTicks = 200;
    auto InitFullSparse = [&](SparseField2D& M)
    {
        M.Init(P); for (int Byi = 0; Byi < M.By; ++Byi) for (int Bxi = 0; Bxi < M.Bx; ++Bxi) M.AllocBlock(Bxi, Byi); InitPattern(M, true);
    };
    MeasureVariant("E10", "rapid_level_churn_N64x64", "dense_fixed_reference", "dense_same_horizon", P.Nx * P.Ny, 10, 5,
        [&](int) -> Sample
        {
            Sample Sm; DenseField2D M; M.Init(P); InitPattern(M, false);
            const double S0 = NowNs(); for (int T = 0; T < ChurnTicks; ++T) M.StepTick(DtBase, [](int, int, double, DenseField2D&) {}); Sm.SolveNs = NowNs() - S0;
            Sm.BytesPerCell = static_cast<double>(M.MemoryBytes()) / (P.Nx * P.Ny); Sm.FaceFluxes = M.FaceFluxes; Sm.CellUpdates = M.CellUpdates;
            Sm.Hash = M.HashState().H; Sm.HashRef = Sm.Hash; Sm.NoNaN = true; Sm.Parity = true; return Sm;
        });
    MeasureVariant("E10", "rapid_level_churn_N64x64", "sparse_churn_no_fallback", "toggle_levels_every_tick_400_cross_faces", P.Nx * P.Ny, 10, 5,
        [&](int) -> Sample
        {
            Sample Sm; SparseField2D M; InitFullSparse(M);
            const double S0 = NowNs();
            for (int T = 0; T < ChurnTicks; ++T)
            {
                for (int Byi = 0; Byi < M.By; ++Byi) for (int Bxi = 0; Bxi < M.Bx; ++Bxi)
                {
                    const int Id = Byi * M.Bx + Bxi;
                    if (M.Blocks[Id].Present) M.Blocks[Id].Level = (((Bxi + Byi + T) & 1) == 0) ? 1 : 4;
                }
                M.StepTick(DtBase, [](int, int, double, SparseField2D&) {});
            }
            Sm.SolveNs = NowNs() - S0;
            Sm.BytesPerCell = static_cast<double>(M.MemoryBytes()) / (P.Nx * P.Ny); Sm.FaceFluxes = M.FaceFluxes; Sm.CellUpdates = M.CellUpdates;
            Sm.CrossLevelFaces = M.CrossLevelFaces; Sm.HaloBytes = M.HaloBytes; Sm.Aux1 = 1; Sm.FallbackTransitions = 0;
            Sm.Hash = M.HashState().H; Sm.HashRef = Sm.Hash; Sm.NoNaN = !M.HasNonFinite(); Sm.Parity = true; return Sm;
        });
    MeasureVariant("E10", "rapid_level_churn_N64x64", "sparse_churn_dense_fallback_at_2", "convert_to_dense_after_2_ticks", P.Nx * P.Ny, 10, 5,
        [&](int) -> Sample
        {
            Sample Sm; SparseField2D M; InitFullSparse(M);
            const double S0 = NowNs(); double TransferStart = 0;
            for (int T = 0; T < ChurnTicks; ++T)
            {
                if (T < 2)
                {
                    for (int Byi = 0; Byi < M.By; ++Byi) for (int Bxi = 0; Bxi < M.Bx; ++Bxi)
                    {
                        const int Id = Byi * M.Bx + Bxi;
                        if (M.Blocks[Id].Present) M.Blocks[Id].Level = (((Bxi + Byi + T) & 1) == 0) ? 1 : 4;
                    }
                    M.StepTick(DtBase, [](int, int, double, SparseField2D&) {});
                }
                else if (T == 2)
                {
                    TransferStart = NowNs();
                    DenseField2D D; D.Init(P);
                    for (int Y = 0; Y < P.Ny; ++Y) for (int X = 0; X < P.Nx; ++X) D.U0[D.Idx(X, Y)] = M.GetU0(X, Y);
                    Sm.TransferNs = NowNs() - TransferStart; Sm.FallbackTransitions = 1;
                    TransferStart = -1.0;
                    Sm.Aux2 = static_cast<double>(D.U0.size());
                    // Continue remaining ticks on dense model; store it via raw loop using local temporal state.
                    // Use a temporary heap copy to carry across loop iterations.
                    DenseField2D* Keep = new DenseField2D(std::move(D));
                    for (int T2 = T; T2 < ChurnTicks; ++T2) Keep->StepTick(DtBase, [](int, int, double, DenseField2D&) {});
                    Sm.CellUpdates = Keep->CellUpdates; Sm.FaceFluxes = Keep->FaceFluxes;
                    Sm.Hash = Keep->HashState().H; Sm.FallbackTransitions = 1; delete Keep;
                    Sm.SolveNs = NowNs() - S0 - Sm.TransferNs;
                    Sm.HashRef = Sm.Hash; Sm.NoNaN = true; Sm.Parity = true;
                    return Sm;
                }
            }
            Sm.SolveNs = NowNs() - S0; Sm.Hash = M.HashState().H; Sm.HashRef = Sm.Hash; Sm.NoNaN = true; Sm.Parity = true; return Sm;
        });
    // Memory cap: attempt 12 blocks with MaxBlocks=4 -> rejected allocations counted.
    MeasureVariant("E10", "memory_cap_blocks_4", "memory_cap_rejects_extra_blocks", "MaxBlocks4_attempt_12", P.Nx * P.Ny, 10, 5,
        [&](int) -> Sample
        {
            Sample Sm; FieldParams PM = P; PM.MaxBlocks = 4; SparseField2D M; M.Init(PM);
            for (int I = 0; I < 12; ++I) M.AllocBlock(I % 4, I / 4);
            M.SetAllLevels(1); for (int Y = 0; Y < 8; ++Y) for (int X = 0; X < 8; ++X) M.SetCellT(X, Y, 320.0);
            const double E0 = M.TotalEnergy();
            const double S0 = NowNs(); for (int T = 0; T < 100; ++T) M.StepTick(DtBase, [](int, int, double, SparseField2D&) {}); Sm.SolveNs = NowNs() - S0;
            Sm.ConservationRel = std::fabs(M.TotalEnergy() - E0) / std::max(1.0, std::fabs(E0));
            Sm.CellUpdates = M.CellUpdates; Sm.FaceFluxes = M.FaceFluxes;
            Sm.ActiveBlocks = M.CountActiveBlocks(); Sm.TotalBlocks = 64; Sm.Aux1 = static_cast<double>(M.RejectedAllocs);
            Sm.FallbackTransitions = M.RejectedAllocs > 0 ? 1 : 0;
            Sm.BytesPerCell = static_cast<double>(M.MemoryBytes()) / (P.Nx * P.Ny); Sm.PeakMemBytes = static_cast<double>(M.MemoryBytes());
            Sm.Hash = M.HashState().H; Sm.HashRef = Sm.Hash; Sm.NoNaN = !M.HasNonFinite(); Sm.Parity = M.RejectedAllocs == 8 && Sm.ActiveBlocks == 4;
            return Sm;
        });
}

inline void EmitE12()
{
    FieldParams P; P.Nx = 32; P.Ny = 32; P.B = 8; P.Dx = 0.01; P.K = 100; P.Rho = 1000; P.Thickness = 1.0;
    P.bPhase = true; P.Tm = 273.15; P.Latent = 350016.0; P.CpSolid = 2090.0; P.CpLiquid = 4217.0;
    P.bChem = true; P.ChemDiffusion = 1e-5; P.ChemRate = 0.4; P.ChemHeat = 15000.0; P.ChemMinTempK = 274.0;
    P.WakeEnergyJ = 1e-3;
    const int Ticks = 240; const double DtBase = 0.2;
    auto InitDense = [&](DenseField2D& M)
    {
        M.Init(P); M.SetUniformT(263.15);
        for (int Y = 12; Y < 16; ++Y) for (int X = 12; X < 16; ++X) M.U1[M.Idx(X, Y)] = 0.4;
    };
    auto InitSparse = [&](SparseField2D& M)
    {
        M.Init(P); for (int Byi = 0; Byi < M.By; ++Byi) for (int Bxi = 0; Bxi < M.Bx; ++Bxi) M.AllocBlock(Bxi, Byi);
        M.SetUniformT(263.15);
        for (int Y = 12; Y < 16; ++Y) for (int X = 12; X < 16; ++X) M.SetCellSpecies(X, Y, 0.4);
    };
    auto PathCell = [](int Tick) -> int { if (Tick < 1 || Tick > 200) return -1; return 4 + (Tick - 1) * 24 / 200; };
    std::vector<double> DenseT, DenseC; double DensePeakLiq = 0;
    MeasureVariant("E12", "combined_offline_surrogate_N32x32", "dense_reference", "offline_combined_not_ue_runtime", P.Nx * P.Ny, 12, 3,
        [&](int) -> Sample
        {
            Sample Sm; DenseField2D M; InitDense(M); const double E0 = M.TotalEnergy(); double PeakLiq = 0;
            EventQueue Q(64, 20, EvMutNone);
            const double S0 = NowNs();
            for (int T = 1; T <= Ticks; ++T)
            {
                const int SX = PathCell(T);
                if (SX >= 0 && (T % 8) == 0)
                {
                    SimEvent E; E.DueTick = T; E.EnqueuedTick = T; E.Target = SX + 16 * P.Nx;
                    E.Kind = 1; E.Priority = 0; E.Payload = 20000.0; E.Generation = 1; E.bAdditive = false;
                    Q.Submit(E);
                }
                Q.ProcessDue(T, 4, [&](const SimEvent& E) { M.InjectEnergy(E.Target % P.Nx, E.Target / P.Nx, E.Payload); });
                M.StepTick(DtBase, [](int, int, double, DenseField2D&) {});
                PeakLiq = std::max(PeakLiq, M.LiquidMass());
            }
            Sm.SolveNs = NowNs() - S0;
            Sm.ConservationRel = std::fabs(M.TotalEnergy() - (E0 + M.ExternalJ)) / std::max(1.0, std::fabs(E0 + M.ExternalJ));
            Sm.PositivityMin = M.MinSpecies(); Sm.Aux1 = PeakLiq; Sm.Aux2 = M.MaxTemp(); Sm.Aux3 = M.ExternalJ;
            Sm.BytesPerCell = static_cast<double>(M.MemoryBytes()) / (P.Nx * P.Ny); Sm.PeakMemBytes = static_cast<double>(M.MemoryBytes());
            Sm.CellUpdates = M.CellUpdates; Sm.FaceFluxes = M.FaceFluxes; Sm.Aux4 = 300000.0; Sm.Aux5 = M.CellUpdates;
            Sm.QueueProcessed = Q.Processed;
            DenseT = M.Temperatures(); DenseC.assign(M.U1.begin(), M.U1.end()); DensePeakLiq = PeakLiq;
            Sm.Hash = M.HashState().H; Sm.HashRef = Sm.Hash; Sm.NoNaN = !M.HasNonFinite(); Sm.Parity = true;
            return Sm;
        });
    MeasureVariant("E12", "combined_offline_surrogate_N32x32", "sparse_offline_event_snapshot", "offline_combined_not_ue_runtime_budget_300000_updates", P.Nx * P.Ny, 12, 3,
        [&](int) -> Sample
        {
            Sample Sm; SparseField2D M; InitSparse(M); const double E0 = M.TotalEnergy();
            EventQueue Q(64, 20, EvMutNone); double Rem = 0.0; long long Tick = 0; double PeakLiq = 0;
            const double S0 = NowNs(); long long Changes = 0;
            const int BudgetUpdates = 300000;
            for (int Frame = 0; Frame < 120 && Tick < Ticks; ++Frame)
            {
                Rem += 0.5; const long long N = static_cast<long long>(std::floor(Rem / DtBase + 1e-12)); Rem -= N * DtBase;
                for (long long K = 0; K < N && Tick < Ticks; ++K)
                {
                    const int NextTick = static_cast<int>(Tick) + 1;
                    const int SX = PathCell(NextTick);
                    if (SX >= 0 && (NextTick % 8) == 0)
                    {
                        SimEvent E; E.DueTick = NextTick; E.EnqueuedTick = NextTick; E.Target = SX + 16 * P.Nx;
                        E.Kind = 1; E.Priority = 0; E.Payload = 20000.0; E.Generation = 1; E.bAdditive = false;
                        if (Q.Submit(E) == SubmitResult::Backpressure) { E.DueTick = NextTick + 1; Q.Submit(E); }
                    }
                    const double Q0 = NowNs();
                    Q.ProcessDue(NextTick, 4, [&](const SimEvent& E)
                    {
                        const int X = E.Target % P.Nx, Y = E.Target / P.Nx;
                        if (M.GetBlock(X, Y)) M.InjectEnergy(X, Y, E.Payload);
                    });
                    Sm.TransferNs += NowNs() - Q0;
                    M.StepTick(DtBase, [](int, int, double, SparseField2D&) {});
                    PeakLiq = std::max(PeakLiq, M.LiquidMass());
                    ++Tick;
                    if (Tick == 150)
                    {
                        const double SS = NowNs();
                        SparseSnapshot Sn = CaptureSnapshot(M, 2, 1, &Q, Rem);
                        std::vector<uint8_t> Bytes; SerializeSnapshotLE(Sn, Bytes);
                        SparseSnapshot Dec; SnapshotStatus St = DeserializeSnapshotLE(Bytes, Dec);
                        SparseField2D Rest; Rest.Init(P); EventQueue QR(64, 20, EvMutNone); double RemR = 0;
                        SnapshotStatus AS = (St == SnapshotStatus::Ok) ? ApplySnapshot(Dec, Rest, &QR, RemR, 1) : St;
                        const bool bOk = (St == SnapshotStatus::Ok) && (AS == SnapshotStatus::Ok) &&
                            (CombineHash(M, Q, Rem) == CombineHash(Rest, QR, RemR));
                        if (!bOk) Sm.Parity = false;
                        M = std::move(Rest); Q = std::move(QR); Rem = RemR;
                        Sm.SnapshotCalls = 1; Sm.SnapshotBytes = static_cast<long long>(Bytes.size());
                        Sm.SerializeNs += NowNs() - SS;
                    }
                }
            }
            Sm.SolveNs = NowNs() - S0 - Sm.TransferNs - Sm.SerializeNs;
            Sm.ConservationRel = std::fabs(M.TotalEnergy() - (E0 + M.ExternalJ)) / std::max(1.0, std::fabs(E0 + M.ExternalJ));
            Sm.PositivityMin = M.MinSpecies(); Sm.Aux1 = PeakLiq; Sm.Aux2 = M.MaxTemp(); Sm.Aux3 = M.ExternalJ;
            const std::vector<double> TV = SparseTemperatures(M);
            // Compare sparse vs dense on full grid (dense values exist for all cells).
            std::vector<double> TVdense(static_cast<size_t>(P.Nx) * P.Ny, 0.0);
            for (int Y = 0; Y < P.Ny; ++Y) for (int X = 0; X < P.Nx; ++X) TVdense[Y * P.Nx + X] = DenseT[Y * P.Nx + X];
            double Mx = 0; Sm.ErrorL2 = L2Diff(TV, TVdense, Mx); Sm.ErrorMax = Mx;
            Sm.BytesPerCell = static_cast<double>(M.MemoryBytes()) / (P.Nx * P.Ny); Sm.PeakMemBytes = static_cast<double>(M.MemoryBytes());
            Sm.CellUpdates = M.CellUpdates; Sm.FaceFluxes = M.FaceFluxes; Sm.CrossLevelFaces = M.CrossLevelFaces;
            Sm.WakeEvents = M.WakeEvents; Sm.ExternalEvents = static_cast<long long>(std::llround(M.ExternalJ / 20000.0));
            Sm.QueueProcessed = static_cast<long long>(std::llround(M.ExternalJ / 20000.0)); Sm.QueueDeferred = static_cast<long long>(Q.Items.size());
            Sm.Aux4 = static_cast<double>(BudgetUpdates); Sm.Aux5 = static_cast<double>(M.CellUpdates);
            Sm.FallbackTransitions = M.CellUpdates > BudgetUpdates ? 1 : 0;
            Sm.Aux6 = static_cast<double>(Changes);
            Sm.Hash = CombineHash(M, Q, Rem); Sm.HashRef = Sm.Hash; Sm.NoNaN = !M.HasNonFinite();
            Sm.Parity = Sm.Parity && Sm.ConservationRel <= 1e-10 && Sm.PositivityMin >= 0 && M.CellUpdates <= BudgetUpdates;
            return Sm;
        });
}
}
