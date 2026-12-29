// ADAPTIVE-TIME-CROSS-SYSTEM-RD-1: result aggregation / NDJSON emitter.
#pragma once
#include "common.hpp"
#include <string>
#include <vector>

namespace AdaptiveTimeRD
{
struct SampleMetrics
{
    double TotalNs = 0, KernelNs = 0, ControlNs = 0, PlanNs = 0, EventNs = 0, QueueNs = 0, SerializeNs = 0;
    double ErrorL2 = 0, ErrorMax = 0, AnalyticL2 = 0, AnalyticMax = 0;
    double ConservationRel = 0, LinearInvRel = 0, EnergyDrift = 0, EnergyDriftCoarse = 0;
    double MassRel = 0, MinSpecies = 10.0, FrontPos = 0, FrontRef = 0, FrontCellsErr = 0;
    double QueueP95 = 0, QueueP99 = 0;
    long long QueueMaxWait = 0, QueueMaxWaitBackground = 0;
    double LiquidMassKg = 0, PeakLiquidKg = 0, MaxTemp = 0, MinTemp = 0, ExternalJ = 0, QueueAged = 0, MaxWaitBackground = 0, RemovedJ = 0;
    long long DamageBroken = 0, FallbackTick = -1;
    long long FaceEvals = 0, CellUpdates = 0, ActiveCellTicks = 0, CrossLevelFaces = 0, SyncTicks = 0;
    long long WakeEvents = 0, ExternalWakes = 0, LevelSwitches = 0, BytesCopied = 0;
    long long QueueSubmitted = 0, QueueCoalesced = 0, QueueProcessed = 0, QueueBackpressure = 0;
    long long QueueDropped = 0, QueueMaxQueue = 0, QueueDeferred = 0;
    long long AllocCalls = 0, AllocBytes = 0;
    long long SerializeCalls = 0, SerializeBytes = 0;
    bool Deterministic = true, Parity = true, NoNaN = true;
    uint64_t Hash = 0, HashRef = 0;
    std::vector<double> Latencies;
};

struct ScenarioResult
{
    std::string Type = "result", Experiment, Scenario, Variant, Note;
    int N = 0, Seed = 0, Samples = 0;
    std::vector<SampleMetrics> Runs;

    void Emit() const
    {
        std::vector<double> Tot, Ker, Ctl, Plan, Ev, Q, Ser, ErrL2, ErrMax, Con, Lin, Drift;
        for (const auto& R : Runs)
        {
            Tot.push_back(R.TotalNs / 1e6);
            Ker.push_back(R.KernelNs / 1e6);
            Ctl.push_back(R.ControlNs / 1e6);
            Plan.push_back(R.PlanNs / 1e6);
            Ev.push_back(R.EventNs / 1e6);
            Q.push_back(R.QueueNs / 1e6);
            Ser.push_back(R.SerializeNs / 1e6);
            ErrL2.push_back(R.ErrorL2); ErrMax.push_back(R.ErrorMax);
            Con.push_back(R.ConservationRel); Lin.push_back(R.LinearInvRel); Drift.push_back(R.EnergyDrift);
        }
        const SampleMetrics& L = Runs.back();
        std::printf("{\"type\":\"%s\",\"experiment\":\"%s\",\"scenario\":\"%s\",\"variant\":\"%s\",\"note\":\"%s\","
            "\"N\":%d,\"seed\":%d,\"samples\":%d,"
            "\"total_ms_median\":%.6g,\"total_ms_p95\":%.6g,\"total_ms_p99\":%.6g,\"total_ms_max\":%.6g,\"total_ms_min\":%.6g,"
            "\"total_ms_spread\":%.6g,\"kernel_ms_median\":%.6g,\"control_ms_median\":%.6g,"
            "\"plan_ms_median\":%.6g,\"event_ms_median\":%.6g,\"queue_ms_median\":%.6g,\"serialize_ms_median\":%.6g,"
            "\"error_l2\":%.9g,\"error_max\":%.9g,\"analytic_l2\":%.9g,\"analytic_max\":%.9g,"
            "\"conservation_rel\":%.9g,\"linear_inv_rel\":%.9g,\"energy_drift\":%.9g,\"mass_rel\":%.9g,"
            "\"min_species\":%.9g,\"front_pos\":%.9g,\"front_ref\":%.9g,\"front_cells_err\":%.9g,"
            "\"face_evals\":%lld,\"cell_updates\":%lld,\"active_cell_ticks\":%lld,\"cross_level_faces\":%lld,"
            "\"sync_ticks\":%lld,\"wake_events\":%lld,\"external_wakes\":%lld,\"level_switches\":%lld,"
            "\"bytes_copied\":%lld,\"alloc_calls\":%lld,\"alloc_bytes\":%lld,"
            "\"queue_submitted\":%lld,\"queue_coalesced\":%lld,\"queue_processed\":%lld,"
            "\"queue_backpressure\":%lld,\"queue_dropped\":%lld,\"queue_max_queue\":%lld,\"queue_deferred\":%lld,"
            "\"queue_p95\":%.6g,\"queue_p99\":%.6g,\"queue_max_wait\":%lld,"
            "\"liquid_mass_kg\":%.9g,\"peak_liquid_kg\":%.9g,\"max_temp_k\":%.9g,\"min_temp_k\":%.9g,\"external_j\":%.9g,"
            "\"removed_j\":%.9g,\"damage_broken\":%lld,\"fallback_tick\":%lld,"
            "\"queue_aged\":%.9g,\"max_wait_background\":%.9g,"
            "\"serialize_calls\":%lld,\"serialize_bytes\":%lld,"
            "\"deterministic\":%s,\"parity\":%s,\"no_nan\":%s,\"hash\":\"%016llx\",\"hash_ref\":\"%016llx\","
            "\"sample_total_ms\":[",
            JsonEscape(Type).c_str(), JsonEscape(Experiment).c_str(), JsonEscape(Scenario).c_str(),
            JsonEscape(Variant).c_str(), JsonEscape(Note).c_str(), N, Seed, Samples,
            Median(Tot), Percentile(Tot, 0.95), P99(Tot), *std::max_element(Tot.begin(), Tot.end()),
            *std::min_element(Tot.begin(), Tot.end()),
            *std::max_element(Tot.begin(), Tot.end()) - *std::min_element(Tot.begin(), Tot.end()),
            Median(Ker), Median(Ctl), Median(Plan), Median(Ev), Median(Q), Median(Ser),
            L.ErrorL2, L.ErrorMax, L.AnalyticL2, L.AnalyticMax,
            L.ConservationRel, L.LinearInvRel, L.EnergyDrift, L.MassRel,
            L.MinSpecies, L.FrontPos, L.FrontRef, L.FrontCellsErr,
            L.FaceEvals, L.CellUpdates, L.ActiveCellTicks, L.CrossLevelFaces, L.SyncTicks,
            L.WakeEvents, L.ExternalWakes, L.LevelSwitches, L.BytesCopied, L.AllocCalls, L.AllocBytes,
            L.QueueSubmitted, L.QueueCoalesced, L.QueueProcessed, L.QueueBackpressure,
            L.QueueDropped, L.QueueMaxQueue, L.QueueDeferred,
            L.QueueP95, L.QueueP99, L.QueueMaxWait,
            L.LiquidMassKg, L.PeakLiquidKg, L.MaxTemp, L.MinTemp, L.ExternalJ, L.RemovedJ, L.DamageBroken, L.FallbackTick,
            L.QueueAged, L.MaxWaitBackground,
            L.SerializeCalls, L.SerializeBytes,
            L.Deterministic ? "true" : "false", L.Parity ? "true" : "false", L.NoNaN ? "true" : "false",
            (unsigned long long)L.Hash, (unsigned long long)L.HashRef);
        for (size_t I = 0; I < Tot.size(); ++I) std::printf("%s%.6g", I ? "," : "", Tot[I]);
        std::printf("]}\n");
    }
};
}
