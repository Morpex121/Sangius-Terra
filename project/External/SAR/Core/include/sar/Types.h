// Sangius Adaptive Runtime (SAR) - standalone core contracts.
// C++17, no UObject/UE headers, no GPU API, no mandatory Python runtime.
#pragma once

#include <cmath>
#include <cstdint>
#include <limits>
#include <map>
#include <string>
#include <vector>

namespace sar {

constexpr const char* kSarVersion = "0.1.0";

enum class ResourceId : int {
    CpuGame = 0,
    CpuWorkers = 1,
    Render = 2,
    Gpu = 3,
    Ram = 4,
    Vram = 5,
    Io = 6,
    Count = 7
};

inline const char* ResourceName(ResourceId r) {
    switch (r) {
        case ResourceId::CpuGame: return "cpu_game";
        case ResourceId::CpuWorkers: return "cpu_workers";
        case ResourceId::Render: return "render";
        case ResourceId::Gpu: return "gpu";
        case ResourceId::Ram: return "ram";
        case ResourceId::Vram: return "vram";
        case ResourceId::Io: return "io";
        default: return "unknown";
    }
}

// A metric is UNKNOWN when absent or invalid; it is never coerced to zero.
struct Metric {
    double value = 0.0;
    bool valid = false;
    bool finite_ok = false;
    bool IsValid() const { return valid && finite_ok && std::isfinite(value); }
    static Metric Known(double v) {
        Metric m;
        m.value = v;
        m.valid = true;
        m.finite_ok = std::isfinite(v);
        return m;
    }
    static Metric Unknown() { return Metric(); }
    static Metric Invalid() {
        Metric m;
        m.valid = true;
        m.finite_ok = false;
        m.value = std::numeric_limits<double>::quiet_NaN();
        return m;
    }
};

// One timestamped observation. Missing metrics are Metric::Unknown().
struct ResourceSnapshot {
    double timestamp_ms = 0.0;
    uint64_t sequence = 0;
    double telemetry_age_ms = 0.0;
    std::string source = "trace";

    Metric frame_ms;
    Metric cpu_game_ms;
    Metric cpu_workers_ms;
    Metric render_ms;
    Metric gpu_ms;
    Metric ram_mb;
    Metric ram_budget_mb;
    Metric vram_mb;
    Metric vram_budget_mb;
    Metric io_ms;
    Metric grains;
    Metric grain_cap;
    Metric vfx_active;
    Metric vfx_cap;
    Metric bodies;
    Metric body_cap;
    Metric queue_age_ms;
    Metric backlog;

    bool HasValidFrame() const { return frame_ms.IsValid(); }
};

struct BudgetEnvelope {
    std::string profile_name = "terralab_33ms";
    std::string device_profile = "rtx3060_laptop_6gb";
    double target_frame_ms = 33.3;
    double calm_ratio = 0.80;
    double min_transition_interval_ms = 3000.0;
    double fast_cooldown_ms = 100.0;
    double max_telemetry_age_ms = 500.0;
    int dwell_windows = 2;             // slow pressure windows to step down
    double calm_hold_ms = 8000.0;      // continuous calm before an upgrade
    double dwell_after_upgrade_ms = 4000.0;
    double min_window_ms = 2000.0;     // time-based p95 window
    int min_window_samples = 8;
    int max_window_samples = 2048;
    double eval_interval_ms = 250.0;
    double unresolved_repeat_ms = 5000.0;

    // Separate resource soft targets (never summed into one scalar).
    Metric cpu_game_soft_ms = Metric::Known(8.0);
    Metric cpu_workers_soft_ms = Metric::Known(8.0);
    Metric render_soft_ms = Metric::Known(6.0);
    Metric gpu_soft_ms = Metric::Known(12.0);
    Metric ram_soft_mb = Metric::Unknown();
    Metric ram_hard_mb = Metric::Unknown();
    Metric vram_soft_mb = Metric::Unknown();
    Metric vram_hard_mb = Metric::Known(6144.0);
    Metric vram_reserve_mb = Metric::Known(320.0);
    Metric io_soft_ms = Metric::Known(4.0);

    double cpu_game_hard_ms = 30.0;
    double cpu_workers_hard_ms = 30.0;
    double render_hard_ms = 20.0;
    double gpu_hard_ms = 33.0;
    double io_hard_ms = 12.0;
    double queue_age_hard_ms = 1000.0;

    // User quality range per actuator (safety floor/ceiling; SAR never leaves it).
    int gpu_decor_min = 1;
    int gpu_decor_max = 4;
    int gpu_decor_start = 4;
    int cpu_quota_min = 0;
    int cpu_quota_max = 3;
    int cpu_quota_start = 0;
    int vram_stream_min = 0;
    int vram_stream_max = 3;
    int vram_stream_start = 0;
    int vfx_adm_min = 0;
    int vfx_adm_max = 2;
    int vfx_adm_start = 0;

    // Cost model (explicitly synthetic estimates for the standalone model).
    double gpu_decor_step_saving_ms = 1.6;
    double gpu_decor_step_quality_loss = 0.12;
    double cpu_quota_step_saving_ms = 2.0;
    double cpu_quota_step_quality_loss = 0.08;
    double vram_stream_step_freed_mb = 384.0;
    double vram_stream_step_quality_loss = 0.10;
    double vfx_adm_step_saving = 0.5;
    double vfx_adm_step_quality_loss = 0.10;

    // Physical caps are OWNED elsewhere (SPF/Unreal). SAR reads them only as indicators.
    int grain_pressure_percent = 90;
    bool physical_caps_read_only = true;

    std::vector<std::string> protected_obligations = {
        "required_physical_support",
        "player_interaction",
        "collision_identity",
        "critical_publication",
        "state_integrity"
    };
};

// Work request for the bounded cooperative scheduler.
struct WorkRequest {
    uint64_t id = 0;
    int work_class = 3;            // 0 critical, 1 urgent, 2 normal, 3 background
    double due_ms = 0.0;           // absolute model deadline; 0 = none
    uint64_t total_units = 1;
    uint64_t remaining_units = 1;
    std::vector<uint64_t> dependencies;
    bool cancellable = true;
    bool required = false;         // protected physical support / obligation
    bool critical = false;
    std::string key;               // generation/revision key for stale result rejection
    uint64_t expected_revision = 0;
    std::string owner = "unknown";
    std::string kind = "work";
};

enum class AckStatus {
    Applied = 0,
    Pending = 1,
    Refused = 2,
    Failed = 3,
    Stale = 4,
    Unknown = 5
};

inline const char* AckStatusName(AckStatus s) {
    switch (s) {
        case AckStatus::Applied: return "APPLIED";
        case AckStatus::Pending: return "PENDING";
        case AckStatus::Refused: return "REFUSED";
        case AckStatus::Failed: return "FAILED";
        case AckStatus::Stale: return "STALE";
        default: return "UNKNOWN";
    }
}

struct ActionRequest {
    std::string decision_id;
    std::string action_id;
    std::string subsystem;
    ResourceId resource = ResourceId::CpuGame;
    int from_level = 0;
    int to_level = 0;
    double requested_at_ms = 0.0;
    double estimate_saving = 0.0;
    std::string estimate_unit = "ms";
    std::string cause;
};

struct Acknowledgement {
    std::string decision_id;
    std::string actuator;
    AckStatus status = AckStatus::Unknown;
    double freed_or_applied = 0.0;
    std::string unit;
    double completion_ms = 0.0;
    uint64_t revision = 0;
    bool duplicate = false;
    std::string message;
};

enum class DecisionStatus {
    Issued = 0,
    Applied = 1,
    Pending = 2,
    RefusedOrUnresolved = 3,
    Superseded = 4,
    Hold = 5,
    RecommendedNotApplied = 6
};

inline const char* DecisionStatusName(DecisionStatus s) {
    switch (s) {
        case DecisionStatus::Issued: return "REQUESTED";
        case DecisionStatus::Applied: return "APPLIED";
        case DecisionStatus::Pending: return "PENDING";
        case DecisionStatus::RefusedOrUnresolved: return "UNRESOLVED";
        case DecisionStatus::Superseded: return "SUPERSEDED";
        case DecisionStatus::RecommendedNotApplied: return "RECOMMENDED_NOT_APPLIED";
        default: return "HOLD";
    }
}

struct QualityOption {
    std::string id;
    std::string subsystem;
    ResourceId resource = ResourceId::CpuGame;
    int level = 0;
    double resource_delta = 0.0;   // negative = savings, positive = cost
    std::string unit;
    double quality_loss = 0.0;
    double transition_cost_ms = 0.0;
    bool reversible = true;
    bool ready = true;
    std::string estimate_source = "SYNTHETIC_MODEL";
    std::string constraints;
};

struct Decision {
    uint64_t sequence = 0;
    std::string decision_id;
    double timestamp_ms = 0.0;
    std::string cause;
    std::string reason;
    std::string subsystem;
    ResourceId resource = ResourceId::CpuGame;
    int from_level = 0;
    int to_level = 0;
    double projected_impact = 0.0;
    std::string impact_unit = "ms";
    std::string quality_loss_model = "SYNTHETIC_MODEL";
    DecisionStatus status = DecisionStatus::Issued;
    std::vector<std::string> protected_work;
    std::vector<std::string> unserved_obligations;
    std::string telemetry_status = "FRESH";
};

} // namespace sar
