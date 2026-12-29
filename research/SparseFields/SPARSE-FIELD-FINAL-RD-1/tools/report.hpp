// SPARSE-FIELD-FINAL-RD-1: flexible result aggregation / NDJSON emitter.
#pragma once
#include "common.hpp"
#include <string>
#include <vector>

namespace SparseRD
{
struct Sample
{
    double TotalNs = 0, SetupNs = 0, SolveNs = 0, TransferNs = 0, SerializeNs = 0, ControlNs = 0;
    double ResidualRel = 0, SolutionL2Rel = 0, SolutionMaxRel = 0, OrderEst = 0;
    double ConservationRel = 0, FluxResidual = 0, MassRel = 0, PositivityMin = 1e9, ConstantError = 0;
    double ErrorL2 = 0, ErrorMax = 0, ErrorL2Rel = 0, ErrorMaxRel = 0, AnalyticL2 = 0, AnalyticMax = 0;
    double BytesPerCell = 0, BytesPerActiveCell = 0, PeakMemBytes = 0;
    long long AllocCalls = 0, AllocBytes = 0;
    long long ActiveBlocks = 0, TotalBlocks = 0, CellUpdates = 0, FaceFluxes = 0, HaloBytes = 0;
    long long CrossLevelFaces = 0, FallbackTransitions = 0, RefineEvents = 0, CoarsenEvents = 0;
    long long Iterations = 0, SolverSetupCalls = 0, SolverResolveCalls = 0;
    long long SnapshotCalls = 0, SnapshotBytes = 0, StaleRejected = 0, AliasRejected = 0, TailRejected = 0;
    long long QueueProcessed = 0, QueueDeferred = 0, WakeEvents = 0, ExternalEvents = 0;
    double Aux1 = 0, Aux2 = 0, Aux3 = 0, Aux4 = 0, Aux5 = 0, Aux6 = 0;
    bool Deterministic = true, Parity = true, NoNaN = true;
    uint64_t Hash = 0, HashRef = 0;
};

struct Result
{
    std::string Type = "result", Experiment, Scenario, Variant, Note;
    int N = 0, Seed = 0, Samples = 0;
    std::vector<Sample> Runs;

    void Emit() const
    {
        const Sample& L = Runs.back();
        auto col = [&](auto fn) { std::vector<double> V; for (const auto& R : Runs) V.push_back(fn(R)); return V; };
        auto Tot = col([](const Sample& R){ return R.TotalNs / 1e6; });
        auto Setup = col([](const Sample& R){ return R.SetupNs / 1e6; });
        auto Solve = col([](const Sample& R){ return R.SolveNs / 1e6; });
        auto Transfer = col([](const Sample& R){ return R.TransferNs / 1e6; });
        auto Serialize = col([](const Sample& R){ return R.SerializeNs / 1e6; });
        auto Control = col([](const Sample& R){ return R.ControlNs / 1e6; });
        std::printf("{\"type\":\"%s\",\"experiment\":\"%s\",\"scenario\":\"%s\",\"variant\":\"%s\",\"note\":\"%s\","
            "\"N\":%d,\"seed\":%d,\"samples\":%d,"
            "\"total_ms_median\":%.6g,\"total_ms_p95\":%.6g,\"total_ms_p99\":%.6g,\"total_ms_max\":%.6g,\"total_ms_min\":%.6g,\"total_ms_spread\":%.6g,"
            "\"setup_ms_median\":%.6g,\"solve_ms_median\":%.6g,\"transfer_ms_median\":%.6g,\"serialize_ms_median\":%.6g,\"control_ms_median\":%.6g,"
            "\"residual_rel\":%.9g,\"solution_l2_rel\":%.9g,\"solution_max_rel\":%.9g,\"order_est\":%.6g,"
            "\"conservation_rel\":%.9g,\"flux_residual\":%.9g,\"mass_rel\":%.9g,\"positivity_min\":%.9g,\"constant_error\":%.9g,"
            "\"error_l2\":%.9g,\"error_max\":%.9g,\"error_l2_rel\":%.9g,\"error_max_rel\":%.9g,\"analytic_l2\":%.9g,\"analytic_max\":%.9g,"
            "\"bytes_per_cell\":%.9g,\"bytes_per_active_cell\":%.9g,\"peak_mem_bytes\":%.9g,"
            "\"alloc_calls\":%lld,\"alloc_bytes\":%lld,"
            "\"active_blocks\":%lld,\"total_blocks\":%lld,\"cell_updates\":%lld,\"face_fluxes\":%lld,\"halo_bytes\":%lld,"
            "\"cross_level_faces\":%lld,\"fallback_transitions\":%lld,\"refine_events\":%lld,\"coarsen_events\":%lld,"
            "\"iterations\":%lld,\"solver_setup_calls\":%lld,\"solver_resolve_calls\":%lld,"
            "\"snapshot_calls\":%lld,\"snapshot_bytes\":%lld,\"stale_rejected\":%lld,\"alias_rejected\":%lld,\"tail_rejected\":%lld,"
            "\"queue_processed\":%lld,\"queue_deferred\":%lld,\"wake_events\":%lld,\"external_events\":%lld,"
            "\"aux1\":%.9g,\"aux2\":%.9g,\"aux3\":%.9g,\"aux4\":%.9g,\"aux5\":%.9g,\"aux6\":%.9g,"
            "\"deterministic\":%s,\"parity\":%s,\"no_nan\":%s,\"hash\":\"%016llx\",\"hash_ref\":\"%016llx\",\"sample_total_ms\":[",
            JsonEscape(Type).c_str(), JsonEscape(Experiment).c_str(), JsonEscape(Scenario).c_str(), JsonEscape(Variant).c_str(),
            JsonEscape(Note).c_str(), N, Seed, Samples,
            Median(Tot), Percentile(Tot,0.95), P99(Tot), *std::max_element(Tot.begin(),Tot.end()), *std::min_element(Tot.begin(),Tot.end()),
            *std::max_element(Tot.begin(),Tot.end()) - *std::min_element(Tot.begin(),Tot.end()),
            Median(Setup), Median(Solve), Median(Transfer), Median(Serialize), Median(Control),
            L.ResidualRel, L.SolutionL2Rel, L.SolutionMaxRel, L.OrderEst,
            L.ConservationRel, L.FluxResidual, L.MassRel, L.PositivityMin, L.ConstantError,
            L.ErrorL2, L.ErrorMax, L.ErrorL2Rel, L.ErrorMaxRel, L.AnalyticL2, L.AnalyticMax,
            L.BytesPerCell, L.BytesPerActiveCell, L.PeakMemBytes,
            L.AllocCalls, L.AllocBytes,
            L.ActiveBlocks, L.TotalBlocks, L.CellUpdates, L.FaceFluxes, L.HaloBytes,
            L.CrossLevelFaces, L.FallbackTransitions, L.RefineEvents, L.CoarsenEvents,
            L.Iterations, L.SolverSetupCalls, L.SolverResolveCalls,
            L.SnapshotCalls, L.SnapshotBytes, L.StaleRejected, L.AliasRejected, L.TailRejected,
            L.QueueProcessed, L.QueueDeferred, L.WakeEvents, L.ExternalEvents,
            L.Aux1, L.Aux2, L.Aux3, L.Aux4, L.Aux5, L.Aux6,
            L.Deterministic ? "true" : "false", L.Parity ? "true" : "false", L.NoNaN ? "true" : "false",
            (unsigned long long)L.Hash, (unsigned long long)L.HashRef);
        for (size_t I = 0; I < Tot.size(); ++I) std::printf("%s%.6g", I ? "," : "", Tot[I]);
        std::printf("]}\n");
    }
};
}
