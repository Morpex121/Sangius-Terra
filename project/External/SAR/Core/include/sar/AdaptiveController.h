// Bidirectional multi-resource adaptive controller.
// Cycle: collect -> normalize -> diagnose -> protect -> choose -> reserve ->
// dispatch -> ack -> observe -> update estimates. No physical caps mutated.
#pragma once

#include "sar/Actuators.h"
#include "sar/Types.h"

#include <cstdint>
#include <deque>
#include <map>
#include <string>
#include <vector>

namespace sar {

struct ControllerStats {
    uint64_t snapshots_accepted = 0;
    uint64_t snapshots_rejected_reordered = 0;
    uint64_t snapshots_rejected_duplicate_seq = 0;
    uint64_t snapshots_rejected_invalid_timestamp = 0;
    uint64_t stale_samples = 0;
    uint64_t invalid_metric_count = 0;
    uint64_t evaluations = 0;
    uint64_t fast_evaluations = 0;
    uint64_t decisions = 0;
    uint64_t downgrades = 0;
    uint64_t upgrades = 0;
    uint64_t applied_acks = 0;
    uint64_t pending_acks = 0;
    uint64_t duplicate_acks_ignored = 0;
    uint64_t failed_acks = 0;
    uint64_t unresolved_events = 0;
    uint64_t unresolved_repeats = 0;
    uint64_t unattributed_frame_pressure = 0;
    uint64_t physical_pressure_observations = 0;
    uint64_t pending_count = 0;
    uint64_t idle_like_samples = 0;
    uint64_t recommendations = 0;
    double applied_vram_freed_mb = 0.0;      // credited ONLY on APPLIED ack
    double pending_vram_freed_mb = 0.0;      // not credited
    double last_p95_frame_ms = 0.0;
    double last_p95_cpu_game_ms = 0.0;
    double last_p95_cpu_workers_ms = 0.0;
    double last_p95_render_ms = 0.0;
    double last_p95_gpu_ms = 0.0;
    double last_p95_io_ms = 0.0;
    double last_effective_vram_mb = 0.0;
    double last_vram_budget_mb = 0.0;
    double last_effective_ram_mb = 0.0;
    double last_ram_budget_mb = 0.0;
    bool physical_caps_modified = false;
};

struct TelemetryEvent {
    double timestamp_ms = 0.0;
    std::string kind;
    std::string detail;
};

struct SubsystemState {
    std::string action_id;
    std::string owner_subsystem;
    ResourceId resource = ResourceId::CpuGame;
    int level = 0;
    int min_level = 0;
    int max_level = 0;
    double step_saving = 0.0;
    std::string unit = "ms";
    double step_quality_loss = 0.0;
    int downgrade_dir = 1; // +1: higher raw level = more throttling; -1: lower raw = worse
    double last_transition_ms = -1e18;
    bool pending_is_upgrade = false;
    int pressure_streak = 0;
    double calm_since_ms = -1.0;
    bool pending = false;
    std::string pending_decision_id;
    int pending_target_level = -1;
    bool last_transition_upgrade = false;
    double unresolved_until_ms = -1e18;
    int unresolved_repeats = 0;
    int applied_count = 0;
    int failed_count = 0;
};

class AdaptiveController {
public:
    AdaptiveController(BudgetEnvelope env, ActuatorRegistry* registry);

    // SHADOW/recommendation-only mode: Core runs the same policy and keeps a
    // bounded internal recommended-level ladder, but never dispatches to an
    // actuator and never mutates real settings. Decisions become
    // RECOMMENDED_NOT_APPLIED instead of APPLIED/PENDING. Default false.
    void SetRecommendationOnly(bool enabled) { recommendation_only_ = enabled; }
    bool IsRecommendationOnly() const { return recommendation_only_; }

    void Observe(const ResourceSnapshot& snap);
    // Explicitly complete actuator work at model time now_ms.
    void PollAcks(double now_ms);

    const std::vector<Decision>& Decisions() const { return decisions_; }
    const std::vector<Acknowledgement>& Acks() const { return acks_; }
    const std::vector<TelemetryEvent>& TelemetryEvents() const { return events_; }
    const ControllerStats& Stats() const { return stats_; }
    const std::vector<SubsystemState>& Subsystems() const { return subs_; }
    const BudgetEnvelope& Envelope() const { return env_; }
    int LevelOf(const std::string& action_id) const;
    uint64_t DecisionHash() const;
    uint64_t FinalStateHash() const;

private:
    struct WindowSample {
        double t_ms = 0.0;
        ResourceSnapshot snap;
    };
    struct P95Set {
        Metric frame;
        Metric cpu_game;
        Metric cpu_workers;
        Metric render;
        Metric gpu;
        Metric io;
        int sample_count = 0;
    };
    struct Pressure {
        bool pressure = false;
        bool hard = false;
        bool unknown = false;
        std::string cause;
        double value = 0.0;
        double soft = 0.0;
        double hard_value = 0.0;
    };

    void PollAcksLocked(double now_ms);
    void PushSample(const ResourceSnapshot& snap);
    P95Set ComputeP95(double latest_t) const;
    void Diagnose(const ResourceSnapshot& snap, const P95Set& p95,
                  const SubsystemState& sub, Pressure& out) const;
    bool IsCalm(const ResourceSnapshot& snap, const P95Set& p95,
                const SubsystemState& sub) const;
    bool HasHeadroom(const ResourceSnapshot& snap, const P95Set& p95,
                     const SubsystemState& sub) const;
    void Evaluate(const ResourceSnapshot& snap, const P95Set& p95, double now_ms);
    void StepLevel(SubsystemState& sub, int target, const std::string& cause,
                   const std::string& reason, const std::string& telemetry_status,
                   double now_ms, double projected_impact, const std::string& unit);
    void RecordUnresolved(SubsystemState& sub, const std::string& cause,
                          const std::string& reason, double now_ms);
    SubsystemState* FindSub(const std::string& action_id);
    void CountInvalidMetrics(const ResourceSnapshot& snap);
    bool CooldownOk(const SubsystemState& sub, double now_ms, bool fast) const;

    BudgetEnvelope env_;
    ActuatorRegistry* registry_ = nullptr;
    std::vector<SubsystemState> subs_;
    std::deque<WindowSample> window_;
    std::vector<Decision> decisions_;
    std::vector<Acknowledgement> acks_;
    std::vector<TelemetryEvent> events_;
    ControllerStats stats_;
    double last_ts_ms_ = -1e18;
    uint64_t last_seq_ = 0;
    double last_eval_ms_ = -1e18;
    double last_valid_now_ms_ = 0.0;
    double last_unattributed_ms_ = -1e18;
    double applied_vram_freed_mb_ = 0.0;
    uint64_t decision_seq_ = 0;
    std::map<std::string, size_t> decision_index_;
    bool saw_valid_anything_ = false;
    bool recommendation_only_ = false;
};

} // namespace sar
