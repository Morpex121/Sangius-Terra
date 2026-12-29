#include "sar/AdaptiveController.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <sstream>

namespace sar {

namespace {
Metric P95Of(std::vector<double> v) {
    if (v.empty()) { return Metric::Unknown(); }
    std::sort(v.begin(), v.end());
    int idx = static_cast<int>(std::ceil(0.95 * static_cast<double>(v.size()))) - 1;
    if (idx < 0) { idx = 0; }
    if (idx >= static_cast<int>(v.size())) { idx = static_cast<int>(v.size()) - 1; }
    return Metric::Known(v[idx]);
}

std::string Fmt(double v, int precision = 3) {
    std::ostringstream os;
    os.setf(std::ios::fixed);
    os.precision(precision);
    os << v;
    return os.str();
}

const char* MetricFieldName(int idx) {
    switch (idx) {
        case 0: return "frame_ms"; case 1: return "cpu_game_ms"; case 2: return "cpu_workers_ms";
        case 3: return "render_ms"; case 4: return "gpu_ms"; case 5: return "ram_mb";
        case 6: return "ram_budget_mb"; case 7: return "vram_mb"; case 8: return "vram_budget_mb";
        case 9: return "io_ms"; case 10: return "grains"; case 11: return "grain_cap";
        case 12: return "vfx_active"; case 13: return "vfx_cap"; case 14: return "bodies";
        case 15: return "body_cap"; case 16: return "queue_age_ms"; case 17: return "backlog";
        default: return "metric";
    }
}
} // namespace

AdaptiveController::AdaptiveController(BudgetEnvelope env, ActuatorRegistry* registry)
    : env_(std::move(env)), registry_(registry) {
    auto add = [&](const std::string& id, const std::string& owner, ResourceId res,
                   int level, int min_level, int max_level, double saving,
                   const std::string& unit, double loss, int downgrade_dir) {
        SubsystemState s;
        s.action_id = id; s.owner_subsystem = owner; s.resource = res;
        s.level = level; s.min_level = min_level; s.max_level = max_level;
        s.step_saving = saving; s.unit = unit; s.step_quality_loss = loss;
        s.downgrade_dir = downgrade_dir;
        subs_.push_back(s);
    };
    add("cpu_work_quota", "cpu_work", ResourceId::CpuGame,
        env.cpu_quota_start, env.cpu_quota_min, env.cpu_quota_max,
        env.cpu_quota_step_saving_ms, "ms", env.cpu_quota_step_quality_loss, +1);
    add("cpu_worker_quota", "cpu_workers", ResourceId::CpuWorkers,
        env.cpu_quota_start, env.cpu_quota_min, env.cpu_quota_max,
        env.cpu_quota_step_saving_ms, "ms", env.cpu_quota_step_quality_loss, +1);
    add("gpu_decor_quality", "gpu_decor", ResourceId::Gpu,
        env.gpu_decor_start, env.gpu_decor_min, env.gpu_decor_max,
        env.gpu_decor_step_saving_ms, "ms", env.gpu_decor_step_quality_loss, -1);
    add("vram_streaming", "vram_stream", ResourceId::Vram,
        env.vram_stream_start, env.vram_stream_min, env.vram_stream_max,
        env.vram_stream_step_freed_mb, "mb", env.vram_stream_step_quality_loss, +1);
    add("vfx_admission", "vfx_admission", ResourceId::Render,
        env.vfx_adm_start, env.vfx_adm_min, env.vfx_adm_max,
        env.vfx_adm_step_saving, "count_frac", env.vfx_adm_step_quality_loss, +1);
    add("ram_streaming", "ram_stream", ResourceId::Ram,
        0, 0, 2, 256.0, "mb", 0.10, +1);
    add("io_throttle", "io_throttle", ResourceId::Io,
        0, 0, 2, 1.0, "ms", 0.05, +1);
}

SubsystemState* AdaptiveController::FindSub(const std::string& action_id) {
    for (auto& s : subs_) { if (s.action_id == action_id) { return &s; } }
    return nullptr;
}

int AdaptiveController::LevelOf(const std::string& action_id) const {
    for (const auto& s : subs_) { if (s.action_id == action_id) { return s.level; } }
    return -1;
}

void AdaptiveController::CountInvalidMetrics(const ResourceSnapshot& snap) {
    const Metric* fields[18] = {
        &snap.frame_ms, &snap.cpu_game_ms, &snap.cpu_workers_ms, &snap.render_ms,
        &snap.gpu_ms, &snap.ram_mb, &snap.ram_budget_mb, &snap.vram_mb, &snap.vram_budget_mb,
        &snap.io_ms, &snap.grains, &snap.grain_cap, &snap.vfx_active, &snap.vfx_cap,
        &snap.bodies, &snap.body_cap, &snap.queue_age_ms, &snap.backlog};
    int invalid_here = 0;
    std::string detail;
    for (int i = 0; i < 18; ++i) {
        if (fields[i]->valid && !fields[i]->IsValid()) {
            ++stats_.invalid_metric_count;
            ++invalid_here;
            if (!detail.empty()) { detail += ","; }
            detail += MetricFieldName(i);
        } else if (!fields[i]->valid) {
            // UNKNOWN is honest; not counted as an invalid value.
        }
    }
    if (invalid_here > 0 && events_.size() < 2048) {
        events_.push_back({snap.timestamp_ms, "INVALID_METRIC", detail});
    }
}

void AdaptiveController::PushSample(const ResourceSnapshot& snap) {
    WindowSample w;
    w.t_ms = snap.timestamp_ms;
    w.snap = snap;
    window_.push_back(w);
    while (static_cast<int>(window_.size()) > env_.max_window_samples) { window_.pop_front(); }
}

AdaptiveController::P95Set AdaptiveController::ComputeP95(double latest_t) const {
    P95Set p;
    const int n = static_cast<int>(window_.size());
    if (n <= 0) { return p; }
    int start = 0;
    const double min_t = latest_t - env_.min_window_ms;
    for (int i = 0; i < n; ++i) {
        if (window_[i].t_ms >= min_t) { start = i; break; }
        start = i + 1;
    }
    if (n - start < env_.min_window_samples) {
        start = std::max(0, n - env_.min_window_samples);
    }
    p.sample_count = n - start;
    std::vector<double> frame, cg, cw, ren, gpu, io;
    const size_t cap = static_cast<size_t>(std::max(0, p.sample_count));
    frame.reserve(cap); cg.reserve(cap); cw.reserve(cap);
    ren.reserve(cap); gpu.reserve(cap); io.reserve(cap);
    for (int i = start; i < n; ++i) {
        const ResourceSnapshot& s = window_[i].snap;
        if (s.frame_ms.IsValid()) { frame.push_back(s.frame_ms.value); }
        if (s.cpu_game_ms.IsValid()) { cg.push_back(s.cpu_game_ms.value); }
        if (s.cpu_workers_ms.IsValid()) { cw.push_back(s.cpu_workers_ms.value); }
        if (s.render_ms.IsValid()) { ren.push_back(s.render_ms.value); }
        if (s.gpu_ms.IsValid()) { gpu.push_back(s.gpu_ms.value); }
        if (s.io_ms.IsValid()) { io.push_back(s.io_ms.value); }
    }
    p.frame = P95Of(frame);
    p.cpu_game = P95Of(cg);
    p.cpu_workers = P95Of(cw);
    p.render = P95Of(ren);
    p.gpu = P95Of(gpu);
    p.io = P95Of(io);
    return p;
}

void AdaptiveController::PollAcks(double now_ms) {
    if (!registry_) { return; }
    std::vector<Acknowledgement> completed = registry_->Tick(now_ms);
    for (const auto& ack : completed) {
        auto it = decision_index_.find(ack.decision_id);
        if (it == decision_index_.end()) { continue; }
        Decision& d = decisions_[it->second];
        SubsystemState* sub = FindSub(d.subsystem);
        if (ack.duplicate) {
            ++stats_.duplicate_acks_ignored;
            continue;
        }
        acks_.push_back(ack);
        if (sub) {
            if (sub->resource == ResourceId::Vram) {
                const double pending_delta = std::fabs(static_cast<double>(sub->pending_target_level - d.from_level)) * sub->step_saving;
                stats_.pending_vram_freed_mb = std::max(0.0, stats_.pending_vram_freed_mb - pending_delta);
            }
            if (ack.status == AckStatus::Applied) {
                const bool is_upgrade = sub->pending_is_upgrade;
                const int old_level = sub->level;
                sub->level = sub->pending_target_level;
                sub->pending = false;
                sub->pending_decision_id.clear();
                sub->pending_target_level = -1;
                sub->last_transition_ms = now_ms;
                sub->last_transition_upgrade = is_upgrade;
                sub->calm_since_ms = now_ms;
                ++sub->applied_count;
                ++stats_.applied_acks;
                if (is_upgrade) { ++stats_.upgrades; } else { ++stats_.downgrades; }
                d.status = DecisionStatus::Applied;
                if (sub->resource == ResourceId::Vram) {
                    applied_vram_freed_mb_ += ack.freed_or_applied;
                    stats_.applied_vram_freed_mb = applied_vram_freed_mb_;
                }
                (void)old_level;
            } else if (ack.status == AckStatus::Failed || ack.status == AckStatus::Refused) {
                sub->pending = false;
                sub->pending_decision_id.clear();
                sub->pending_target_level = -1;
                ++sub->failed_count;
                ++stats_.failed_acks;
                d.status = DecisionStatus::RefusedOrUnresolved;
                d.unserved_obligations.push_back("actuator_failed:" + sub->action_id);
                sub->unresolved_until_ms = now_ms + env_.unresolved_repeat_ms;
                events_.push_back({now_ms, "ACTUATOR_FAILED", sub->action_id + ":" + ack.message});
            }
        }
    }
    uint64_t pending = 0;
    for (const auto& s : subs_) { if (s.pending) { ++pending; } }
    stats_.pending_count = pending;
}

void AdaptiveController::Diagnose(const ResourceSnapshot& snap, const P95Set& p95,
                                  const SubsystemState& sub, Pressure& out) const {
    out = Pressure();
    const std::string& id = sub.action_id;
    if (id == "cpu_work_quota" || id == "cpu_worker_quota") {
        const Metric& m = id == "cpu_work_quota" ? p95.cpu_game : p95.cpu_workers;
        const Metric& soft = id == "cpu_work_quota" ? env_.cpu_game_soft_ms : env_.cpu_workers_soft_ms;
        const double hard = id == "cpu_work_quota" ? env_.cpu_game_hard_ms : env_.cpu_workers_hard_ms;
        const Metric& cur = id == "cpu_work_quota" ? snap.cpu_game_ms : snap.cpu_workers_ms;
        if (!cur.IsValid() || !m.IsValid() || !soft.IsValid()) { out.unknown = true; return; }
        out.value = m.value; out.soft = soft.value; out.hard_value = hard;
        out.pressure = m.value > soft.value;
        out.hard = m.value > hard;
        out.cause = id == "cpu_work_quota" ? "cpu_game_spearhead_ms" : "cpu_workers_spearhead_ms";
        if (out.pressure) {
            out.cause = id == "cpu_work_quota" ? "cpu_game_overload" : "cpu_workers_overload";
        }
        return;
    }
    if (id == "gpu_decor_quality") {
        if (!snap.gpu_ms.IsValid() || !snap.render_ms.IsValid()) { out.unknown = true; return; }
        bool any = false;
        bool unknown = false;
        if (p95.gpu.IsValid() && env_.gpu_soft_ms.IsValid()) {
            any = true;
            const double ratio = p95.gpu.value / std::max(1e-9, env_.gpu_soft_ms.value);
            if (p95.gpu.value > env_.gpu_soft_ms.value) {
                out.pressure = true; out.cause = "gpu_overload";
                out.value = p95.gpu.value; out.soft = env_.gpu_soft_ms.value;
                out.hard_value = env_.gpu_hard_ms;
            }
            if (p95.gpu.value > env_.gpu_hard_ms) { out.hard = true; out.cause = "gpu_hard_overload"; }
            (void)ratio;
        } else { unknown = true; }
        if (p95.render.IsValid() && env_.render_soft_ms.IsValid()) {
            any = true;
            if (p95.render.value > env_.render_soft_ms.value) {
                if (!out.pressure) {
                    out.value = p95.render.value; out.soft = env_.render_soft_ms.value;
                }
                out.pressure = true;
                if (!out.hard) { out.cause = "render_submission_pressure"; }
                out.hard_value = env_.render_hard_ms;
            }
            if (p95.render.value > env_.render_hard_ms) { out.hard = true; out.cause = "render_submission_hard_overload"; }
        } else { unknown = true; }
        if (!any && unknown) { out.unknown = true; }
        else if (unknown && !out.pressure) { out.unknown = true; }
        return;
    }
    if (id == "vram_streaming") {
        if (!snap.vram_mb.IsValid() || snap.vram_mb.value < 0.0) { out.unknown = true; return; }
        double budget = env_.vram_hard_mb.IsValid() ? env_.vram_hard_mb.value : -1.0;
        if (snap.vram_budget_mb.IsValid() && snap.vram_budget_mb.value > 0.0) {
            budget = budget > 0.0 ? std::min(budget, snap.vram_budget_mb.value) : snap.vram_budget_mb.value;
        }
        if (budget <= 0.0) { out.unknown = true; return; }
        const double reserve = env_.vram_reserve_mb.IsValid() ? env_.vram_reserve_mb.value : 0.0;
        double soft = budget - reserve;
        if (env_.vram_soft_mb.IsValid()) { soft = std::min(soft, env_.vram_soft_mb.value); }
        // Effective usage credits ONLY APPLIED releases, never PENDING ones.
        const double effective = std::max(0.0, snap.vram_mb.value - applied_vram_freed_mb_);
        out.value = effective; out.soft = soft; out.hard_value = budget;
        out.pressure = effective > soft;
        out.hard = effective > budget;
        out.cause = out.hard ? "vram_budget_below_usage" : "vram_budget_reserve_pressure";
        return;
    }
    if (id == "vfx_admission") {
        if (!snap.vfx_active.IsValid() || !snap.vfx_cap.IsValid() || snap.vfx_cap.value <= 0.0) {
            out.unknown = true; return;
        }
        // vfx counts are current-snapshot values; no stale window dependency.
        out.value = snap.vfx_active.value; out.soft = snap.vfx_cap.value; out.hard_value = snap.vfx_cap.value;
        out.pressure = snap.vfx_active.value >= snap.vfx_cap.value;
        out.hard = false; // count threshold, never escalates frame/resource ladder by itself
        out.cause = "vfx_pool_full";
        return;
    }
    if (id == "ram_streaming") {
        if (!snap.ram_mb.IsValid() || snap.ram_mb.value < 0.0) { out.unknown = true; return; }
        double budget = -1.0;
        if (snap.ram_budget_mb.IsValid() && snap.ram_budget_mb.value > 0.0) { budget = snap.ram_budget_mb.value; }
        else if (env_.ram_hard_mb.IsValid()) { budget = env_.ram_hard_mb.value; }
        if (budget <= 0.0) { out.unknown = true; return; }
        double soft = budget * 0.85;
        if (env_.ram_soft_mb.IsValid()) { soft = std::min(soft, env_.ram_soft_mb.value); }
        out.value = snap.ram_mb.value; out.soft = soft; out.hard_value = budget;
        out.pressure = snap.ram_mb.value > soft;
        out.hard = snap.ram_mb.value > budget;
        out.cause = out.hard ? "ram_hard_pressure" : "ram_soft_pressure";
        return;
    }
    if (id == "io_throttle") {
        if (!snap.io_ms.IsValid() || !p95.io.IsValid() || !env_.io_soft_ms.IsValid()) { out.unknown = true; return; }
        out.value = p95.io.value; out.soft = env_.io_soft_ms.value; out.hard_value = env_.io_hard_ms;
        out.pressure = p95.io.value > env_.io_soft_ms.value;
        out.hard = p95.io.value > env_.io_hard_ms;
        out.cause = "io_overload";
        if (snap.queue_age_ms.IsValid() && snap.queue_age_ms.value > env_.queue_age_hard_ms) {
            out.pressure = true; out.hard = true; out.cause = "queue_age_hard";
            out.value = snap.queue_age_ms.value; out.soft = env_.queue_age_hard_ms * 0.5;
            out.hard_value = env_.queue_age_hard_ms;
        }
        return;
    }
    return;
}

bool AdaptiveController::IsCalm(const ResourceSnapshot& snap, const P95Set& p95,
                                const SubsystemState& sub) const {
    const std::string& id = sub.action_id;
    const double ratio = env_.calm_ratio;
    if (id == "cpu_work_quota") {
        return p95.cpu_game.IsValid() && env_.cpu_game_soft_ms.IsValid() &&
               p95.cpu_game.value < env_.cpu_game_soft_ms.value * ratio &&
               p95.frame.IsValid() && p95.frame.value < env_.target_frame_ms * ratio;
    }
    if (id == "cpu_worker_quota") {
        return p95.cpu_workers.IsValid() && env_.cpu_workers_soft_ms.IsValid() &&
               p95.cpu_workers.value < env_.cpu_workers_soft_ms.value * ratio &&
               p95.frame.IsValid() && p95.frame.value < env_.target_frame_ms * ratio;
    }
    if (id == "gpu_decor_quality") {
        if (!p95.gpu.IsValid() || !p95.render.IsValid() || !p95.frame.IsValid()) { return false; }
        if (!env_.gpu_soft_ms.IsValid() || !env_.render_soft_ms.IsValid()) { return false; }
        return p95.gpu.value < env_.gpu_soft_ms.value * ratio &&
               p95.render.value < env_.render_soft_ms.value * ratio &&
               p95.frame.value < env_.target_frame_ms * ratio;
    }
    if (id == "vram_streaming") {
        if (!snap.vram_mb.IsValid()) { return false; }
        double budget = env_.vram_hard_mb.IsValid() ? env_.vram_hard_mb.value : -1.0;
        if (snap.vram_budget_mb.IsValid() && snap.vram_budget_mb.value > 0.0) {
            budget = budget > 0.0 ? std::min(budget, snap.vram_budget_mb.value) : snap.vram_budget_mb.value;
        }
        if (budget <= 0.0) { return false; }
        const double reserve = env_.vram_reserve_mb.IsValid() ? env_.vram_reserve_mb.value : 0.0;
        double soft = budget - reserve;
        if (env_.vram_soft_mb.IsValid()) { soft = std::min(soft, env_.vram_soft_mb.value); }
        const double effective = std::max(0.0, snap.vram_mb.value - applied_vram_freed_mb_);
        return effective < soft * ratio;
    }
    if (id == "vfx_admission") {
        return snap.vfx_active.IsValid() && snap.vfx_cap.IsValid() && snap.vfx_cap.value > 0.0 &&
               snap.vfx_active.value < snap.vfx_cap.value * 0.5;
    }
    if (id == "ram_streaming") {
        if (!snap.ram_mb.IsValid()) { return false; }
        double budget = snap.ram_budget_mb.IsValid() ? snap.ram_budget_mb.value : -1.0;
        if (budget <= 0.0) { return false; }
        return snap.ram_mb.value < budget * 0.85 * ratio;
    }
    if (id == "io_throttle") {
        return p95.io.IsValid() && env_.io_soft_ms.IsValid() &&
               p95.io.value < env_.io_soft_ms.value * ratio;
    }
    return false;
}

bool AdaptiveController::HasHeadroom(const ResourceSnapshot& snap, const P95Set& p95,
                                     const SubsystemState& sub) const {
    const std::string& id = sub.action_id;
    const double ratio = env_.calm_ratio;
    if (id == "cpu_work_quota") {
        if (!p95.cpu_game.IsValid() || !p95.frame.IsValid()) { return false; }
        const double projected = p95.cpu_game.value + env_.cpu_quota_step_saving_ms;
        return projected <= env_.cpu_game_soft_ms.value * ratio &&
               p95.frame.value < env_.target_frame_ms * ratio;
    }
    if (id == "cpu_worker_quota") {
        if (!p95.cpu_workers.IsValid() || !p95.frame.IsValid()) { return false; }
        const double projected = p95.cpu_workers.value + env_.cpu_quota_step_saving_ms;
        return projected <= env_.cpu_workers_soft_ms.value * ratio &&
               p95.frame.value < env_.target_frame_ms * ratio;
    }
    if (id == "gpu_decor_quality") {
        if (!p95.gpu.IsValid() || !p95.render.IsValid() || !p95.frame.IsValid()) { return false; }
        const double projected = p95.gpu.value + env_.gpu_decor_step_saving_ms;
        return projected <= env_.gpu_soft_ms.value * ratio &&
               p95.render.value + 0.2 <= env_.render_soft_ms.value * ratio &&
               p95.frame.value + env_.gpu_decor_step_saving_ms < env_.target_frame_ms * ratio;
    }
    if (id == "vram_streaming") {
        if (!snap.vram_mb.IsValid()) { return false; }
        double budget = env_.vram_hard_mb.IsValid() ? env_.vram_hard_mb.value : -1.0;
        if (snap.vram_budget_mb.IsValid() && snap.vram_budget_mb.value > 0.0) {
            budget = budget > 0.0 ? std::min(budget, snap.vram_budget_mb.value) : snap.vram_budget_mb.value;
        }
        if (budget <= 0.0) { return false; }
        const double reserve = env_.vram_reserve_mb.IsValid() ? env_.vram_reserve_mb.value : 0.0;
        const double effective = std::max(0.0, snap.vram_mb.value - applied_vram_freed_mb_);
        const double projected = effective + env_.vram_stream_step_freed_mb + reserve;
        return projected <= budget * ratio;
    }
    if (id == "vfx_admission") {
        return snap.vfx_active.IsValid() && snap.vfx_cap.IsValid() &&
               snap.vfx_active.value < snap.vfx_cap.value * 0.25;
    }
    if (id == "ram_streaming") {
        if (!snap.ram_mb.IsValid()) { return false; }
        double budget = snap.ram_budget_mb.IsValid() ? snap.ram_budget_mb.value : -1.0;
        if (budget <= 0.0) { return false; }
        return snap.ram_mb.value + 256.0 <= budget * 0.85 * ratio;
    }
    if (id == "io_throttle") {
        return p95.io.IsValid() && env_.io_soft_ms.IsValid() &&
               p95.io.value + 0.5 <= env_.io_soft_ms.value * ratio;
    }
    return false;
}

bool AdaptiveController::CooldownOk(const SubsystemState& sub, double now_ms, bool fast) const {
    const double gap = fast ? env_.fast_cooldown_ms : env_.min_transition_interval_ms;
    return (now_ms - sub.last_transition_ms) >= gap;
}

void AdaptiveController::RecordUnresolved(SubsystemState& sub, const std::string& cause,
                                          const std::string& reason, double now_ms) {
    ++decision_seq_;
    Decision d;
    d.sequence = decision_seq_;
    d.decision_id = "d" + std::to_string(decision_seq_) + "-" + sub.action_id + "-unresolved";
    d.timestamp_ms = now_ms;
    d.cause = cause;
    d.reason = reason;
    d.subsystem = sub.action_id;
    d.resource = sub.resource;
    d.from_level = sub.level;
    d.to_level = sub.level;
    d.projected_impact = 0.0;
    d.impact_unit = sub.unit;
    d.status = DecisionStatus::RefusedOrUnresolved;
    d.protected_work = env_.protected_obligations;
    d.unserved_obligations.push_back("explicit_unresolved:" + sub.action_id);
    d.telemetry_status = "FRESH";
    decision_index_[d.decision_id] = decisions_.size();
    decisions_.push_back(d);
    ++stats_.decisions;
    ++stats_.unresolved_events;
    if (sub.unresolved_until_ms > -1e17) { ++stats_.unresolved_repeats; }
    sub.unresolved_until_ms = now_ms + env_.unresolved_repeat_ms;
    if (events_.size() < 2048) { events_.push_back({now_ms, "UNRESOLVED", sub.action_id + ":" + cause}); }
}

void AdaptiveController::StepLevel(SubsystemState& sub, int target, const std::string& cause,
                                   const std::string& reason, const std::string& telemetry_status,
                                   double now_ms, double projected_impact, const std::string& unit) {
    const int from = sub.level;
    const bool is_downgrade = ((target - from) * sub.downgrade_dir) > 0;
    ++decision_seq_;
    Decision d;
    d.sequence = decision_seq_;
    d.decision_id = "d" + std::to_string(decision_seq_) + "-" + sub.action_id + "-" +
                    std::to_string(from) + "to" + std::to_string(target);
    d.timestamp_ms = now_ms;
    d.cause = cause;
    d.reason = reason;
    d.subsystem = sub.action_id;
    d.resource = sub.resource;
    d.from_level = from;
    d.to_level = target;
    d.projected_impact = projected_impact;
    d.impact_unit = unit;
    d.status = DecisionStatus::Issued;
    d.protected_work = env_.protected_obligations;
    d.protected_work.push_back("physical_caps_unchanged");
    d.telemetry_status = telemetry_status;
    decision_index_[d.decision_id] = decisions_.size();
    if (recommendation_only_) {
        // Same policy state machine, but no executor and no false APPLIED.
        d.status = DecisionStatus::RecommendedNotApplied;
        d.reason = reason + " [SHADOW recommendation only; not applied]";
        decisions_.push_back(d);
        ++stats_.decisions;
        ++stats_.recommendations;
        sub.level = target;
        sub.last_transition_ms = now_ms;
        sub.last_transition_upgrade = !is_downgrade;
        sub.calm_since_ms = now_ms;
        sub.pressure_streak = 0;
        return;
    }
    decisions_.push_back(d);
    ++stats_.decisions;

    ActionRequest req;
    req.decision_id = d.decision_id;
    req.action_id = sub.action_id;
    req.subsystem = sub.owner_subsystem;
    req.resource = sub.resource;
    req.from_level = from;
    req.to_level = target;
    req.requested_at_ms = now_ms;
    req.estimate_saving = projected_impact;
    req.estimate_unit = unit;
    req.cause = cause;

    if (!registry_ || !registry_->Has(sub.action_id)) {
        Acknowledgement ack;
        ack.decision_id = d.decision_id;
        ack.actuator = sub.action_id;
        ack.status = AckStatus::Refused;
        ack.completion_ms = now_ms;
        ack.message = "actuator missing/unavailable: explicit UNRESOLVED; physical caps untouched";
        acks_.push_back(ack);
        Decision& stored = decisions_[decision_index_[d.decision_id]];
        stored.status = DecisionStatus::RefusedOrUnresolved;
        stored.unserved_obligations.push_back("missing_actuator:" + sub.action_id);
        ++stats_.unresolved_events;
        sub.unresolved_until_ms = now_ms + env_.unresolved_repeat_ms;
        if (events_.size() < 2048) { events_.push_back({now_ms, "MISSING_ACTUATOR", sub.action_id}); }
        return;
    }
    Acknowledgement ack;
    registry_->Dispatch(req, now_ms, ack);
    acks_.push_back(ack);
    Decision& stored = decisions_[decision_index_[d.decision_id]];
    if (ack.duplicate) {
        ++stats_.duplicate_acks_ignored;
        stored.status = ack.status == AckStatus::Pending ? DecisionStatus::Pending : DecisionStatus::Applied;
        return;
    }
    if (ack.status == AckStatus::Applied) {
        sub.level = target;
        sub.last_transition_ms = now_ms;
        sub.last_transition_upgrade = !is_downgrade;
        sub.calm_since_ms = now_ms;
        sub.pressure_streak = 0;
        ++sub.applied_count;
        ++stats_.applied_acks;
        if (is_downgrade) { ++stats_.downgrades; } else { ++stats_.upgrades; }
        stored.status = DecisionStatus::Applied;
        if (sub.resource == ResourceId::Vram) {
            applied_vram_freed_mb_ += ack.freed_or_applied;
            stats_.applied_vram_freed_mb = applied_vram_freed_mb_;
        }
    } else if (ack.status == AckStatus::Pending) {
        sub.pending = true;
        sub.pending_decision_id = d.decision_id;
        sub.pending_target_level = target;
        sub.pending_is_upgrade = !is_downgrade;
        stored.status = DecisionStatus::Pending;
        ++stats_.pending_acks;
        if (sub.resource == ResourceId::Vram) {
            stats_.pending_vram_freed_mb += std::fabs(static_cast<double>(target - from)) * sub.step_saving;
        }
    } else {
        stored.status = DecisionStatus::RefusedOrUnresolved;
        stored.unserved_obligations.push_back("actuator_refused_or_failed:" + sub.action_id + ":" + ack.message);
        ++stats_.failed_acks;
        ++sub.failed_count;
        sub.unresolved_until_ms = now_ms + env_.unresolved_repeat_ms;
        events_.push_back({now_ms, "ACTUATOR_FAILED", sub.action_id + ":" + ack.message});
    }
}

void AdaptiveController::Evaluate(const ResourceSnapshot& snap, const P95Set& p95, double now_ms) {
    stats_.last_p95_frame_ms = p95.frame.IsValid() ? p95.frame.value : 0.0;
    stats_.last_p95_cpu_game_ms = p95.cpu_game.IsValid() ? p95.cpu_game.value : 0.0;
    stats_.last_p95_cpu_workers_ms = p95.cpu_workers.IsValid() ? p95.cpu_workers.value : 0.0;
    stats_.last_p95_render_ms = p95.render.IsValid() ? p95.render.value : 0.0;
    stats_.last_p95_gpu_ms = p95.gpu.IsValid() ? p95.gpu.value : 0.0;
    stats_.last_p95_io_ms = p95.io.IsValid() ? p95.io.value : 0.0;
    if (snap.vram_mb.IsValid()) {
        double budget = env_.vram_hard_mb.IsValid() ? env_.vram_hard_mb.value : 0.0;
        if (snap.vram_budget_mb.IsValid() && snap.vram_budget_mb.value > 0.0) {
            budget = budget > 0.0 ? std::min(budget, snap.vram_budget_mb.value) : snap.vram_budget_mb.value;
        }
        stats_.last_effective_vram_mb = std::max(0.0, snap.vram_mb.value - applied_vram_freed_mb_);
        stats_.last_vram_budget_mb = budget;
    }
    if (snap.ram_mb.IsValid()) {
        double budget = snap.ram_budget_mb.IsValid() ? snap.ram_budget_mb.value : 0.0;
        if (budget <= 0.0 && env_.ram_hard_mb.IsValid()) { budget = env_.ram_hard_mb.value; }
        stats_.last_effective_ram_mb = snap.ram_mb.value;
        stats_.last_ram_budget_mb = budget;
    }

    // Read-only physical count indicators: observe only, never mutate.
    if (snap.grains.IsValid() && snap.grain_cap.IsValid() && snap.grain_cap.value > 0.0 &&
        snap.grains.value > snap.grain_cap.value * (env_.grain_pressure_percent / 100.0)) {
        ++stats_.physical_pressure_observations;
    }
    if (snap.bodies.IsValid() && snap.body_cap.IsValid() && snap.body_cap.value > 0.0 &&
        snap.bodies.value > snap.body_cap.value) {
        ++stats_.physical_pressure_observations;
    }

    // Fast lane: hard caps only (still bounded one step per evaluation, cooldown respected).
    bool fast_did_anything = false;
    for (auto& sub : subs_) {
        if (sub.pending) { continue; }
        Pressure pr;
        Diagnose(snap, p95, sub, pr);
        if (pr.hard && pr.pressure) {
            const int next = sub.level + sub.downgrade_dir;
            const bool in_bounds = sub.downgrade_dir > 0 ? next <= sub.max_level : next >= sub.min_level;
            if (in_bounds && CooldownOk(sub, now_ms, true) && now_ms >= sub.unresolved_until_ms) {
                const double impact = (sub.resource == ResourceId::Vram)
                    ? -sub.step_saving : -sub.step_saving;
                ++stats_.fast_evaluations;
                StepLevel(sub, next, "hard_cap_fast:" + pr.cause,
                          "fast admission: hard cap exceeded; reserve protected; one bounded step",
                          "FRESH", now_ms, impact, sub.unit);
                fast_did_anything = true;
            }
        }
    }
    (void)fast_did_anything;

    // Slow feedback controller on a fixed evaluation interval.
    if (now_ms - last_eval_ms_ < env_.eval_interval_ms && !fast_did_anything) { return; }
    if (p95.sample_count < env_.min_window_samples) { return; }
    last_eval_ms_ = now_ms;
    ++stats_.evaluations;

    bool any_pressure = false;
    for (const auto& sub : subs_) {
        Pressure pr;
        Diagnose(snap, p95, sub, pr);
        if (pr.pressure) { any_pressure = true; }
    }
    if (p95.frame.IsValid() && p95.frame.value > env_.target_frame_ms && !any_pressure) {
        // Frame pressure not attributable to a valid resource scope: explicit UNKNOWN, no unsafe action.
        if (now_ms - last_unattributed_ms_ >= env_.unresolved_repeat_ms) {
            last_unattributed_ms_ = now_ms;
            ++stats_.unattributed_frame_pressure;
            if (events_.size() < 2048) {
                events_.push_back({now_ms, "UNATTRIBUTED_FRAME_PRESSURE", "no valid resource scope above soft target"});
            }
        }
    }

    for (auto& sub : subs_) {
        Pressure pr;
        Diagnose(snap, p95, sub, pr);
        if (sub.pending) { continue; }
        if (pr.pressure) {
            ++sub.pressure_streak;
            sub.calm_since_ms = -1.0;
            const int next = sub.level + sub.downgrade_dir;
            const bool in_bounds = sub.downgrade_dir > 0 ? next <= sub.max_level : next >= sub.min_level;
            if (!in_bounds) {
                if (now_ms >= sub.unresolved_until_ms) {
                    RecordUnresolved(sub, "pressure_at_min_level:" + pr.cause,
                                     "resource pressure unresolved at minimum allowed quality; no fake fix, obligations preserved",
                                     now_ms);
                }
                continue;
            }
            if (now_ms < sub.unresolved_until_ms) { continue; }
            if (sub.pressure_streak >= env_.dwell_windows && CooldownOk(sub, now_ms, false)) {
                StepLevel(sub, next, pr.cause,
                          "sustained pressure above soft target (dwell met); one reversible quality step; reserve kept",
                          "FRESH", now_ms, -sub.step_saving, sub.unit);
            }
        } else {
            sub.pressure_streak = 0;
            // Unknown/invalid current telemetry: conservative hold; never an upgrade.
            if (pr.unknown) { sub.calm_since_ms = -1.0; continue; }
            // Upgrades ONLY on fresh telemetry (stale is filtered before Evaluate) and with headroom.
            if (!IsCalm(snap, p95, sub) || !HasHeadroom(snap, p95, sub)) {
                sub.calm_since_ms = -1.0;
                continue;
            }
            if (sub.calm_since_ms < 0.0) { sub.calm_since_ms = now_ms; }
            const int up = sub.level - sub.downgrade_dir;
            const bool in_bounds = sub.downgrade_dir > 0 ? up >= sub.min_level : up <= sub.max_level;
            if (!in_bounds) { continue; }
            const double hold = sub.last_transition_upgrade ? env_.dwell_after_upgrade_ms : env_.calm_hold_ms;
            if ((now_ms - sub.calm_since_ms) >= hold && CooldownOk(sub, now_ms, false) &&
                now_ms >= sub.unresolved_until_ms) {
                StepLevel(sub, up, "calm_headroom:" + sub.action_id,
                          "continuous calm with actual headroom and reserve kept; gradual quality restoration within user ceiling",
                          "FRESH", now_ms, sub.step_saving, sub.unit);
                sub.calm_since_ms = now_ms;
            }
        }
    }
}

void AdaptiveController::Observe(const ResourceSnapshot& snap) {
    if (!std::isfinite(snap.timestamp_ms)) {
        ++stats_.snapshots_rejected_invalid_timestamp;
        return;
    }
    const double now = snap.timestamp_ms;
    if (now > last_valid_now_ms_) { last_valid_now_ms_ = now; }
    if (now <= last_ts_ms_) {
        ++stats_.snapshots_rejected_reordered;
        if (events_.size() < 2048) { events_.push_back({now, "REORDERED_TIMESTAMP", "snapshot ignored"}); }
        return;
    }
    if (stats_.snapshots_accepted > 0 && snap.sequence <= last_seq_) {
        ++stats_.snapshots_rejected_duplicate_seq;
        if (events_.size() < 2048) { events_.push_back({now, "DUPLICATE_SEQUENCE", "snapshot ignored"}); }
        return;
    }
    last_ts_ms_ = now;
    last_seq_ = snap.sequence;
    ++stats_.snapshots_accepted;

    // Complete pending actuator work at model time (advances even if telemetry stale).
    PollAcks(now);

    const bool stale = !std::isfinite(snap.telemetry_age_ms) || snap.telemetry_age_ms > env_.max_telemetry_age_ms;
    if (stale) {
        ++stats_.stale_samples;
        if (events_.size() < 2048) {
            events_.push_back({now, "STALE_TELEMETRY", "hold; no upgrades on stale telemetry"});
        }
        for (auto& s : subs_) {
            s.calm_since_ms = -1.0;
            s.pressure_streak = 0;
        }
        return;
    }

    CountInvalidMetrics(snap);
    PushSample(snap);
    const P95Set p95 = ComputeP95(now);

    // Idle / frame-cap detection: low scopes with no pressure are not bottlenecks.
    const bool low_like = p95.frame.IsValid() && p95.frame.value < env_.target_frame_ms * 0.6 &&
                          (!p95.cpu_game.IsValid() || p95.cpu_game.value < env_.cpu_game_soft_ms.value * 0.5) &&
                          (!p95.gpu.IsValid() || p95.gpu.value < env_.gpu_soft_ms.value * 0.5);
    if (low_like) { ++stats_.idle_like_samples; }

    if (p95.sample_count >= env_.min_window_samples) {
        Evaluate(snap, p95, now);
    }
}

uint64_t AdaptiveController::DecisionHash() const {
    uint64_t h = 1469598103934665603ULL;
    auto mix = [&](uint64_t v) { h ^= v; h *= 1099511628211ULL; };
    for (const auto& d : decisions_) {
        mix(d.sequence);
        uint64_t bits = 0;
        std::memcpy(&bits, &d.timestamp_ms, sizeof(bits));
        mix(bits);
        for (char c : d.subsystem) { mix(static_cast<unsigned char>(c)); }
        for (char c : d.cause) { mix(static_cast<unsigned char>(c)); }
        mix(static_cast<uint64_t>(d.from_level + 100));
        mix(static_cast<uint64_t>(d.to_level + 100));
        mix(static_cast<uint64_t>(d.status));
        for (const auto& o : d.unserved_obligations) {
            for (char c : o) { mix(static_cast<unsigned char>(c)); }
        }
    }
    return h;
}

uint64_t AdaptiveController::FinalStateHash() const {
    uint64_t h = DecisionHash();
    auto mix = [&](uint64_t v) { h ^= v; h *= 1099511628211ULL; };
    for (const auto& s : subs_) {
        for (char c : s.action_id) { mix(static_cast<unsigned char>(c)); }
        mix(static_cast<uint64_t>(s.level + 100));
    }
    return h;
}

} // namespace sar
