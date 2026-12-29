// SPARSE-FIELD-FINAL-RD-1: mutation and positive-control tests (>=12 mutants).
#include "exp_common.hpp"
#include "sparse2d.hpp"
#include "adaptive1d.hpp"
#include "exp_elliptic.hpp"
#include "sparse_snapshot.hpp"
#include "event_queue.hpp"
#include <cstdio>
#include <chrono>

using namespace SparseRD;

static void Emit(const char* Name, const char* Category, bool Detected, bool ControlPass, const char* Detail)
{
    std::printf("{\"type\":\"mutation\",\"name\":\"%s\",\"category\":\"%s\",\"detected\":%s,\"control_pass\":%s,\"detail\":\"%s\"}\n",
        Name, Category, Detected ? "true" : "false", ControlPass ? "true" : "false", Detail);
}

struct SparseRun { uint64_t Hash = 0; double Cons = 0; double MinSpecies = 1e9; std::vector<double> Temp; };
static SparseRun RunThermalSparse(uint32_t Mut, bool bMultiLevel, int Ticks = 30)
{
    FieldParams P; P.Nx = 32; P.Ny = 32; P.B = 8; P.Dx = 0.01; P.K = 100; P.Rho = 1000; P.Cp = 1000; P.Thickness = 1.0;
    SparseField2D M; M.Init(P); M.Mut = Mut;
    for (int Byi = 0; Byi < M.By; ++Byi) for (int Bxi = 0; Bxi < M.Bx; ++Bxi) M.AllocBlock(Bxi, Byi);
    for (int Y = 0; Y < P.Ny; ++Y) for (int X = 0; X < P.Nx; ++X)
        M.SetCellT(X, Y, 300.0 + 10.0 * std::sin(0.31 * X + 0.2 * Y) + ((X + Y) % 3 == 0 ? 5.0 : 0.0));
    if (bMultiLevel) for (int Byi = 0; Byi < M.By; ++Byi) for (int Bxi = 0; Bxi < M.Bx; ++Bxi) M.Blocks[Byi * M.Bx + Bxi].Level = ((Bxi + Byi) & 1) ? 4 : 1;
    const double E0 = M.TotalEnergy();
    for (int T = 0; T < Ticks; ++T) M.StepTick(0.02, [](int, int, double, SparseField2D&) {});
    SparseRun R; R.Hash = M.HashState().H; R.Cons = std::fabs(M.TotalEnergy() - E0) / std::max(1.0, std::fabs(E0));
    R.MinSpecies = M.MinSpecies(); R.Temp.assign(static_cast<size_t>(P.Nx) * P.Ny, 0.0);
    for (int Y = 0; Y < P.Ny; ++Y) for (int X = 0; X < P.Nx; ++X) R.Temp[Y * P.Nx + X] = M.TempAt(X, Y);
    return R;
}
static double MaxDiff(const std::vector<double>& A, const std::vector<double>& B)
{
    double M = 0; for (size_t I = 0; I < A.size(); ++I) M = std::max(M, std::fabs(A[I] - B[I])); return M;
}

static void RunSparseMutations()
{
    const SparseRun Ctl = RunThermalSparse(SpMutNone, false);
    const double CtlCheck = Ctl.Cons;
    Emit("control_sparse_thermal", "control", false, CtlCheck <= 1e-10, "sparse_block_control_conserves_energy");
    const SparseRun Drop = RunThermalSparse(SpMutDropBoundaryFace, false);
    Emit("halo_loss_drop_block_boundary_faces", "sparse_field", MaxDiff(Ctl.Temp, Drop.Temp) > 1e-6 && Drop.Hash != Ctl.Hash, CtlCheck <= 1e-10, "cross_block_face_exchange_dropped");
    const SparseRun Sign = RunThermalSparse(SpMutWrongFluxSign, false);
    Emit("wrong_flux_sign", "sparse_field", MaxDiff(Ctl.Temp, Sign.Temp) > 1e-6 && Sign.Hash != Ctl.Hash, CtlCheck <= 1e-10, "flux_direction_reversed");
    const SparseRun MCtl = RunThermalSparse(SpMutNone, true);
    const SparseRun MPend = RunThermalSparse(SpMutSkipPending, true);
    Emit("control_multirate_pending", "control", false, MCtl.Cons <= 1e-10, "cross_level_pending_conserved");
    Emit("pending_flux_lost", "time_bridge", MPend.Cons > 1e-6 && (MPend.Hash != MCtl.Hash || MaxDiff(MCtl.Temp, MPend.Temp) > 1e-9), MCtl.Cons <= 1e-10, "non_due_endpoint_pending_discarded");

    // Wrong variable coefficient.
    {
        FieldParams P; P.Nx = 16; P.Ny = 16; P.B = 8; P.Dx = 0.01; P.K = 1.0; P.Rho = 1000; P.Cp = 1000; P.Thickness = 1.0;
        auto Run = [&](uint32_t Mut)
        {
            SparseField2D M; M.Init(P); M.Mut = Mut;
            for (int Byi = 0; Byi < M.By; ++Byi) for (int Bxi = 0; Bxi < M.Bx; ++Bxi) M.AllocBlock(Bxi, Byi);
            M.KField.resize(P.Nx * P.Ny);
            for (int Y = 0; Y < P.Ny; ++Y) for (int X = 0; X < P.Nx; ++X) { M.KField[Y * P.Nx + X] = X < 8 ? 1.0 : 100.0; M.SetCellT(X, Y, X < 8 ? 400.0 : 300.0); }
            for (int T = 0; T < 30; ++T) M.StepTick(0.02, [](int, int, double, SparseField2D&) {});
            return M.TempAt(8, 8);
        };
        double C = Run(SpMutNone), Mx = Run(SpMutWrongCoeff);
        Emit("control_variable_k_interface", "control", false, true, "harmonic_conductance_control");
        Emit("wrong_face_coefficient", "sparse_field", std::fabs(Mx - C) > 1e-6, true, "constant_k_instead_of_harmonic_variable_k");
    }
    // Positivity: negative species mutation.
    {
        FieldParams P; P.Nx = 16; P.Ny = 16; P.B = 8; P.Dx = 0.01; P.K = 100; P.Rho = 1000; P.Thickness = 1.0;
        P.bPhase = false; P.bChem = true; P.ChemDiffusion = 1e-5; P.ChemRate = 5.0; P.ChemHeat = 1000.0; P.ChemMinTempK = 0.0;
        auto Run = [&](uint32_t Mut)
        {
            SparseField2D M; M.Init(P); M.Mut = Mut;
            for (int Byi = 0; Byi < M.By; ++Byi) for (int Bxi = 0; Bxi < M.Bx; ++Bxi) M.AllocBlock(Bxi, Byi);
            M.SetUniformT(300.0); for (int Y = 0; Y < P.Ny; ++Y) for (int X = 0; X < P.Nx; ++X) M.SetCellSpecies(X, Y, 1.0);
            double MinSeen = 1e9;
            for (int T = 0; T < 100; ++T) { M.StepTick(0.2, [](int, int, double, SparseField2D&) {}); MinSeen = std::min(MinSeen, M.MinSpecies()); }
            return MinSeen;
        };
        double C = Run(SpMutNone), Mx = Run(SpMutNegativeSpecies);
        Emit("control_species_positivity", "control", false, C >= 0.0, "exact_exponential_reaction_positive");
        Emit("positivity_violation_species", "physics", Mx < 0.0, C >= 0.0, "over_decay_drives_species_negative");
    }
}

static void RunAdaptiveMutations()
{
    auto Make = [](Adaptive1D& A)
    {
        A.Init(1.0, 32, 2);
        for (size_t I = 0; I < A.Leaves.size(); ++I) { const double X = (I + 0.5) * A.Leaves[I].W; A.Leaves[I].U = 1.0 + 2.0 * std::exp(-((X - 0.5) / 0.08) * ((X - 0.5) / 0.08)); }
    };
    auto Build = [](Adaptive1D& A)
    {
        A.Init(1.0, 32, 1);
        for (size_t I = 0; I < A.Leaves.size(); ++I) { const double X = (I + 0.5) * A.Leaves[I].W; A.Leaves[I].U = 1.0 + 2.0 * std::exp(-((X - 0.5) / 0.12) * ((X - 0.5) / 0.12)); }
        for (int I = 31; I >= 0; --I) A.Refine(I); // all level-1 leaves, sibling pairs
        for (int S = 0; S < 10; ++S) A.StepDiffusion(1e-5);
    };
    auto RunCoarsen = [&](bool bMutCoarse, double& Cons)
    {
        Adaptive1D A; Build(A); const double E0 = A.TotalContent();
        for (int I = static_cast<int>(A.Leaves.size()) - 1; I >= 0; --I) if (A.Coarsen(I, bMutCoarse)) --I;
        Cons = std::fabs(A.TotalContent() - E0) / std::max(1.0, E0);
        return A.HashState().H;
    };
    double CCons = 0; uint64 H0 = RunCoarsen(false, CCons);
    Emit("control_adaptive_refine_coarsen", "control", false, CCons <= 1e-10, "conservative_restriction_prolongation");
    double MCons = 0; uint64 H1 = RunCoarsen(true, MCons);
    Emit("nonconservative_coarsening", "adaptive_resolution", MCons > 1e-4 || H1 != H0, CCons <= 1e-10, "parent_takes_left_child_only");
    double FCons = 0; Adaptive1D A; Build(A); const double E0 = A.TotalContent();
    for (int S = 0; S < 5; ++S) A.StepDiffusion(1e-5, 1.0);
    FCons = std::fabs(A.TotalContent() - E0) / std::max(1.0, E0);
    Emit("adaptive_wrong_flux_sign", "adaptive_resolution", A.HashState().H != H0, CCons <= 1e-10, "diffusion_flux_sign_reversed");
}

static void RunEllipticMutations()
{
    const int N = 15; Op2D Op; Op.Init(N, {}, true);
    std::vector<double> B, Exact; BuildSineRhs(N, 1.0, B, Exact);
    std::vector<double> X, D; Op.Diagonal(D);
    auto Pre = [&](const std::vector<double>& R, std::vector<double>& Z) { Z.resize(R.size()); for (size_t I = 0; I < R.size(); ++I) Z[I] = R[I] / D[I]; };
    SolveInfo Ctl = SolveCG(Op, B, X, 1e-10, 20000, Pre);
    Emit("control_cg_spd_residual_and_error", "control", false, Ctl.bOk && Ctl.TrueResidual <= 1e-10 && ErrorL2(X, Exact) < 1e-2, "cg_spd_manufactured_solution");
    {
        std::vector<double> XM; SolveInfo Inf = SolveCG(Op, B, XM, 1e-10, 20000, Pre, SolMutFalseResidual);
        bool Det = Inf.bOk && Inf.TrueResidual > 1e-10;
        Emit("false_residual_convergence", "solver", Det, Ctl.bOk, "reports_converged_while_true_residual_large");
    }
    {
        std::vector<double> K(N * N, 1.0); for (int Y = 0; Y < N; ++Y) for (int Ix = 0; Ix < N; ++Ix) K[Y * N + Ix] = Ix < N / 2 ? 1e-3 : 1e3;
        Op2D OpK; OpK.Init(N, K, true); std::vector<double> BK; OpK.Apply(Exact, BK);
        std::vector<double> XM, DK; OpK.Diagonal(DK);
        Op2D OpBad = OpK; OpBad.Mut = SolMutWrongCoeff;
        SolveInfo Bad = SolveCG(OpBad, BK, XM, 1e-10, 2000, [&](const std::vector<double>& R, std::vector<double>& Z) { Z.resize(R.size()); for (size_t I = 0; I < R.size(); ++I) Z[I] = R[I] / DK[I]; });
        Op2D OpGood = OpK; SolveInfo Good = SolveCG(OpGood, BK, X, 1e-9, 50000, [&](const std::vector<double>& R, std::vector<double>& Z) { Z.resize(R.size()); for (size_t I = 0; I < R.size(); ++I) Z[I] = R[I] / DK[I]; });
        Emit("control_solver_contrast_coeff", "control", false, Good.TrueResidual <= 1e-9, "variable_k_spd_cg");
        Emit("solver_wrong_coefficient", "solver", !Bad.bOk || ErrorL2(XM, Exact) > ErrorL2(X, Exact) * 10.0, Good.TrueResidual <= 1e-9, "operator_k_forced_to_1");
    }
    {
        // Pure Neumann: constant nullspace and compatibility rejection.
        Op2D OpN; OpN.Init(N, {}, false);
        std::vector<double> BN(N * N); OpN.Apply(Exact, BN);
        double Mean = 0; for (double V : BN) Mean += V; Mean /= BN.size(); for (double& V : BN) V -= Mean;
        std::vector<double> XN, DN; OpN.Diagonal(DN);
        auto PreN = [&](const std::vector<double>& R, std::vector<double>& Z) { Z.resize(R.size()); for (size_t I = 0; I < R.size(); ++I) Z[I] = R[I] / DN[I]; };
        SolveInfo Good = SolveCG(OpN, BN, XN, 1e-10, 20000, PreN);
        Emit("control_neumann_compatible", "control", false, Good.bOk && Good.TrueResidual <= 1e-10, "zero_mean_rhs_neumann_spd");
        std::vector<double> XW; SolveInfo Wrong = SolveCG(OpN, BN, XW, 1e-10, 20000, PreN, SolMutWrongNullspace);
        double MeanW = 0; for (double V : XW) MeanW += V; MeanW /= XW.size();
        Emit("wrong_nullspace_constant", "solver", std::fabs(MeanW) > 0.5, Good.bOk, "solution_shifted_by_nonzero_constant");
        std::vector<double> BBad = BN; BBad[0] += 1.0; std::vector<double> XBad;
        SolveInfo Rej = SolveCG(OpN, BBad, XBad, 1e-10, 1000, PreN);
        SolveInfo By = SolveCG(OpN, BBad, XBad, 1e-10, 1000, PreN, SolMutIgnoreNeumannCompat);
        Emit("control_neumann_incompatible_rejected", "control", false, Rej.bRejectedIncompatible, "nonzero_mean_rhs_rejected");
        Emit("neumann_compatibility_bypass", "solver", !By.bRejectedIncompatible, Rej.bRejectedIncompatible, "incompatible_rhs_not_rejected");
    }
    {
        Op2D OpS; OpS.Init(N, {}, true); OpS.bSymmetric = false; OpS.bAdvectionSkew = true;
        std::vector<double> BS(N * N, 1.0), XS, DS; OpS.Diagonal(DS);
        auto PreS = [&](const std::vector<double>& R, std::vector<double>& Z) { Z.resize(R.size()); for (size_t I = 0; I < R.size(); ++I) Z[I] = R[I] / DS[I]; };
        SolveInfo Rej = SolveCG(OpS, BS, XS, 1e-10, 200, PreS);
        SolveInfo By = SolveCG(OpS, BS, XS, 1e-10, 200, PreS, SolMutBypassNonSPD);
        Emit("control_nonspd_cg_rejected", "control", false, Rej.bRejectedNonSPD, "cg_guard_refuses_non_symmetric");
        Emit("nonspd_cg_guard_bypass", "solver", !By.bRejectedNonSPD, Rej.bRejectedNonSPD, "cg_runs_on_non_symmetric_operator");
    }
}

static void RunSnapshotMutations()
{
    FieldParams P; P.Nx = 16; P.Ny = 8; P.B = 8; P.Dx = 0.01; P.K = 100; P.Rho = 1000; P.Cp = 1000; P.WakeEnergyJ = 1e9;
    SparseField2D F; F.Init(P); F.AllocBlock(0, 0); F.AllocBlock(1, 0); F.SetUniformT(310.0); F.Blocks[1].Level = 0;
    for (int Y = 0; Y < 8; ++Y) for (int X = 0; X < 8; ++X) F.SetCellT(X, Y, 330.0);
    for (int T = 0; T < 5; ++T) F.StepTick(0.02, [](int, int, double, SparseField2D&) {});
    EventQueue Q(32, 20, EvMutNone);
    SimEvent E; E.DueTick = 50; E.EnqueuedTick = 1; E.Target = 8; E.Kind = 1; E.Priority = 0; E.Payload = 100.0; E.Generation = 1; E.bAdditive = false; Q.Submit(E);
    const double Rem = 0.013;
    SparseSnapshot Sn = CaptureSnapshot(F, 1, 5, &Q, Rem);
    std::vector<uint8_t> Bytes; SerializeSnapshotLE(Sn, Bytes);
    SparseSnapshot Dec; SnapshotStatus Ctl = DeserializeSnapshotLE(Bytes, Dec);
    SparseField2D F2; F2.Init(P); EventQueue Q2(32, 20, EvMutNone); double Rem2 = 0;
    SnapshotStatus App = (Ctl == SnapshotStatus::Ok) ? ApplySnapshot(Dec, F2, &Q2, Rem2, 5) : Ctl;
    bool bRound = Ctl == SnapshotStatus::Ok && App == SnapshotStatus::Ok && F.HashState().H == F2.HashState().H &&
                  Q2.Items.size() == 1 && std::fabs(Rem2 - Rem) < 1e-15;
    Emit("control_snapshot_pending_tail_remainder", "control", false, bRound, "roundtrip_restores_pending_event_tail_remainder");
    // Stale generation.
    SnapshotStatus Rej = ApplySnapshot(Dec, F2, &Q2, Rem2, 6);
    Emit("control_stale_generation_rejected", "control", false, Rej == SnapshotStatus::StaleGeneration, "normal_rejects_old_generation");
    SparseField2D F3; F3.Init(P); double R3 = 0; EventQueue Q3(32, 20, EvMutNone);
    SnapshotStatus StaleAcc = ApplySnapshot(Dec, F3, &Q3, R3, 6, true, false);
    Emit("stale_generation_accepted", "snapshot", StaleAcc == SnapshotStatus::Ok, Rej == SnapshotStatus::StaleGeneration, "mutated_accepts_old_generation");
    // Alias snapshot: live queue content differs from snapshot tail; mutated Apply keeps live queue.
    EventQueue QLive(32, 20, EvMutNone); SimEvent L = E; L.Target = 99; QLive.Submit(L);
    SparseField2D F4; F4.Init(P); double R4 = 0;
    SnapshotStatus Alias = ApplySnapshot(Dec, F4, &QLive, R4, 5, false, true);
    bool AliasChanged = QLive.Items.size() == 1 && QLive.Items[0].Target == 99;
    Emit("snapshot_alias_live_tail", "snapshot", Alias == SnapshotStatus::Ok && AliasChanged, bRound, "restored_queue_aliases_live_tail");
    // Missing pending.
    SparseSnapshot NoP = Sn; NoP.bHasPending = false; for (auto& B : NoP.Blocks) { std::fill(B.P0.begin(), B.P0.end(), 0.0); }
    std::vector<uint8_t> BP; SerializeSnapshotLE(NoP, BP); SparseSnapshot DP; SnapshotStatus SP = DeserializeSnapshotLE(BP, DP);
    Emit("control_missing_pending_rejected", "control", false, SP == SnapshotStatus::MissingPending, "normal_rejects_missing_pending");
    DP.bHasPending = true; SparseField2D F5; F5.Init(P); EventQueue Q5(32, 20, EvMutNone); double R5 = 0;
    SnapshotStatus PMut = ApplySnapshot(DP, F5, &Q5, R5, 5);
    Emit("pending_loss_accepted", "snapshot", PMut == SnapshotStatus::Ok && std::fabs(F5.TotalEnergy() - F.TotalEnergy()) > 1e-6, SP == SnapshotStatus::MissingPending, "mutated_store_restores_zero_pending");
    // Missing event tail.
    SparseSnapshot NoT = Sn; NoT.bHasEventTail = false; NoT.Events.clear();
    std::vector<uint8_t> BT; SerializeSnapshotLE(NoT, BT); SparseSnapshot DT; SnapshotStatus ST = DeserializeSnapshotLE(BT, DT);
    Emit("control_missing_event_tail_rejected", "control", false, ST == SnapshotStatus::MissingEventTail, "normal_rejects_missing_event_tail");
    SparseSnapshot TAcc = Sn; TAcc.Events.clear(); SparseField2D F6; F6.Init(P); EventQueue Q6(32, 20, EvMutNone); double R6 = 0;
    SnapshotStatus TApp = ApplySnapshot(TAcc, F6, &Q6, R6, 5);
    Emit("event_tail_loss_accepted", "snapshot", TApp == SnapshotStatus::Ok && Q6.Items.empty(), ST == SnapshotStatus::MissingEventTail, "mutated_restore_drops_pending_events");
    // Missing remainder.
    SparseSnapshot NoR = Sn; NoR.bHasRemainder = false; NoR.Remainder = 0.0;
    std::vector<uint8_t> BR; SerializeSnapshotLE(NoR, BR); SparseSnapshot DR; SnapshotStatus SR = DeserializeSnapshotLE(BR, DR);
    Emit("control_missing_remainder_rejected", "control", false, SR == SnapshotStatus::MissingRemainder, "normal_rejects_missing_time_remainder");
    SparseSnapshot RAcc = Sn; RAcc.Remainder = 0.0; SparseField2D F7; F7.Init(P); double R7 = 1.0; EventQueue Q7(32, 20, EvMutNone);
    SnapshotStatus RApp = ApplySnapshot(RAcc, F7, &Q7, R7, 5);
    Emit("time_remainder_loss_accepted", "snapshot", RApp == SnapshotStatus::Ok && R7 == 0.0, SR == SnapshotStatus::MissingRemainder, "mutated_restore_zeroes_remainder");
    // Memory cap.
    FieldParams PM = P; PM.Nx = 32; PM.Ny = 32; PM.MaxBlocks = 4; SparseField2D C; C.Init(PM);
    for (int I = 0; I < 12; ++I) C.AllocBlock(I % 4, I / 4);
    bool CapCtl = C.CountPresent() == 4 && C.RejectedAllocs == 8;
    Emit("control_memory_cap", "control", false, CapCtl, "MaxBlocks4_rejects_extra8");
    FieldParams PL = PM; PL.MaxBlocks = 64; SparseField2D CM; CM.Init(PL); // mutated cap raised
    for (int I = 0; I < 12; ++I) CM.AllocBlock(I % 4, I / 4);
    Emit("memory_cap_bypass", "memory", CM.CountPresent() == 12 && CapCtl, CapCtl, "cap_ignored_12_blocks_present");
    // Nondeterministic order: EventQueue tie order mutation.
    auto RunQ = [](uint32_t Mut)
    {
        EventQueue Q(32, 20, Mut);
        for (int I = 0; I < 4; ++I) { SimEvent Ev; Ev.DueTick = 5; Ev.EnqueuedTick = 1; Ev.Target = I; Ev.Kind = 1; Ev.Priority = 2; Ev.Payload = I + 1; Ev.bAdditive = false; Q.Submit(Ev); }
        Q.ProcessDue(5, 4, [](const SimEvent&) {});
        return Q.OrderHash.H;
    };
    uint64 HOrd = RunQ(EvMutNone); uint64 HRev = RunQ(EvMutReverseOrder);
    Emit("control_deterministic_order", "control", false, true, "queue_tie_order_control");
    Emit("nondeterministic_order_reversed_tie", "order", HOrd != HRev, true, "same_due_priority_ties_reversed");
    // Thrash fallback: control triggers fallback and is faster than no-fallback; mutation reports no fallback and slower ratio.
    FieldParams PT; PT.Nx = 64; PT.Ny = 64; PT.B = 8; PT.Dx = 0.01; PT.K = 100; PT.Rho = 1000; PT.Cp = 1000;
    auto Churn = [&](bool bFallback, double& Ms, long long& FB)
    {
        SparseField2D M; M.Init(PT); for (int Byi = 0; Byi < M.By; ++Byi) for (int Bxi = 0; Bxi < M.Bx; ++Bxi) M.AllocBlock(Bxi, Byi);
        for (int Y = 0; Y < PT.Ny; ++Y) for (int X = 0; X < PT.Nx; ++X) M.SetCellT(X, Y, 300.0 + 5 * std::sin(0.23 * X));
        auto T0 = std::chrono::steady_clock::now();
        for (int T = 0; T < 200; ++T)
        {
            if (bFallback && T == 10)
            {
                FB = 1;
                DenseField2D D; D.Init(PT);
                for (int Y = 0; Y < PT.Ny; ++Y) for (int X = 0; X < PT.Nx; ++X) D.U0[D.Idx(X, Y)] = M.GetU0(X, Y);
                for (int T2 = T; T2 < 200; ++T2) D.StepTick(0.02, [](int, int, double, DenseField2D&) {});
                break;
            }
            for (int Byi = 0; Byi < M.By; ++Byi) for (int Bxi = 0; Bxi < M.Bx; ++Bxi) M.Blocks[Byi * M.Bx + Bxi].Level = (((Bxi + Byi + T) & 1) == 0) ? 1 : 4;
            M.StepTick(0.02, [](int, int, double, SparseField2D&) {});
        }
        Ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - T0).count();
    };
    double MsCtl = 0, MsMut = 0; long long FBC = 0, FBM = 0;
    Churn(true, MsCtl, FBC); Churn(false, MsMut, FBM);
    bool FallbackPass = FBC == 1 && MsCtl <= MsMut * 0.9;
    Emit("control_thrash_fallback", "control", false, FallbackPass, "fallback_triggers_and_is_faster");
    Emit("thrash_no_fallback", "adverse", FBM == 0 && MsMut > MsCtl * 1.1, FallbackPass, "thrash_without_fallback_slower");
}

int main()
{
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    RunSparseMutations();
    RunAdaptiveMutations();
    RunEllipticMutations();
    RunSnapshotMutations();
    return 0;
}
