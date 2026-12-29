// BASELINE_MODEL port of SIM-LOAD-C2 governor policy. See LegacyGovernor.h.
#include "sar/LegacyGovernor.h"

#include <algorithm>
#include <cmath>

namespace sar {

namespace {
double Clamp(double v, double lo, double hi) { return v < lo ? lo : (v > hi ? hi : v); }
int RoundToIntLikeUe(double v) {
    // FMath::RoundToInt rounds halfway away from zero.
    return static_cast<int>(v >= 0.0 ? std::floor(v + 0.5) : std::ceil(v - 0.5));
}
int CeilToIntLikeUe(double v) { return static_cast<int>(std::ceil(v)); }
} // namespace

LegacyGovernor::LegacyGovernor(int baseline_cap_local, int baseline_cap_global,
                               int baseline_vfx_cap, int body_cap)
    : baseline_cap_local_(baseline_cap_local),
      baseline_cap_global_(baseline_cap_global),
      baseline_vfx_cap_(baseline_vfx_cap),
      body_cap_(body_cap),
      cap_local_(baseline_cap_local),
      cap_global_(baseline_cap_global) {}

void LegacyGovernor::PushSample(double frame_ms) {
    if (static_cast<int>(sample_ms_.size()) != MaxWindowSamples) {
        sample_ms_.assign(MaxWindowSamples, 0.0);
        sample_time_s_.assign(MaxWindowSamples, 0.0);
        sample_head_ = 0;
        sample_count_ = 0;
    }
    if (sample_count_ == MaxWindowSamples) {
        sample_ms_[sample_head_] = frame_ms;
        sample_time_s_[sample_head_] = elapsed_s_;
        sample_head_ = (sample_head_ + 1) % MaxWindowSamples;
        return;
    }
    const int index = (sample_head_ + sample_count_) % MaxWindowSamples;
    sample_ms_[index] = frame_ms;
    sample_time_s_[index] = elapsed_s_;
    ++sample_count_;
}

void LegacyGovernor::FeedFrameMs(double frame_ms, int grains, int vfx_active, int bodies) {
    if (!(frame_ms >= 0.0)) { return; }
    elapsed_s_ += frame_ms * 0.001;
    PushSample(frame_ms);
    current_grains_ = grains;
    current_vfx_ = vfx_active;
    current_bodies_ = bodies;

    int window_samples = 0;
    double window_ms = 0.0;
    last_p95_ms_ = ComputeWindowP95Ms(window_samples, window_ms);
    last_window_ms_ = window_ms;
    if (window_samples < MinWindowFrames) { return; }
    const double eval_dt = elapsed_s_ - last_eval_s_;
    if (eval_dt < EvalIntervalSeconds) { return; }
    last_eval_s_ = elapsed_s_;
    // EnforceCaps at the start of each evaluation mirrors the original
    // EvaluateWindow -> ApplyCapsForLevel if dirty; merge grains to the reduced cap.
    const int target = std::min(cap_local_, cap_global_);
    if (level_ > 0 && current_grains_ > target) {
        grain_merges_ += current_grains_ - target;
        current_grains_ = target;
    }
    EvaluateWindow(eval_dt);
    // FNV-1a sample of observed level, same style as historical determinism test.
    level_hash_ ^= static_cast<uint64_t>(level_);
    level_hash_ *= 1099511628211ULL;
}

double LegacyGovernor::ComputeWindowP95Ms(int& out_sample_count, double& out_window_ms) const {
    out_sample_count = 0;
    out_window_ms = 0.0;
    const int n = sample_count_;
    if (n <= 0) { return 0.0; }
    const double min_time_s = elapsed_s_ - WindowSeconds;
    std::vector<double> values;
    values.reserve(n);
    double oldest = 0.0, newest = 0.0;
    bool first = true;
    for (int i = 0; i < n; ++i) {
        const int index = (sample_head_ + i) % MaxWindowSamples;
        const double stamp = sample_time_s_[index];
        const bool inside_window = stamp >= min_time_s;
        const bool among_newest = (n - i) <= MinWindowFrames;
        if (!inside_window && !among_newest) { continue; }
        values.push_back(sample_ms_[index]);
        if (first) { oldest = stamp; newest = stamp; first = false; }
        else { oldest = std::min(oldest, stamp); newest = std::max(newest, stamp); }
    }
    out_sample_count = static_cast<int>(values.size());
    if (out_sample_count <= 0) { return 0.0; }
    out_window_ms = (newest - oldest) * 1000.0;
    std::sort(values.begin(), values.end());
    const int idx = std::max(0, std::min(out_sample_count - 1,
        CeilToIntLikeUe(0.95 * static_cast<double>(out_sample_count)) - 1));
    return values[idx];
}

bool LegacyGovernor::IsOverloaded() const {
    if (last_p95_ms_ > FrameBudgetMs) { return true; }
    if (current_bodies_ > body_cap_) { return true; }
    const int ref_cap = cap_local_; // captured data cap (restored exactly at L0)
    if (ref_cap > 0 && current_grains_ > RoundToIntLikeUe(ref_cap * GrainPressureFraction)) { return true; }
    if (baseline_vfx_cap_ > 0 && current_vfx_ >= baseline_vfx_cap_) { return true; }
    return false;
}

void LegacyGovernor::EvaluateWindow(double eval_dt) {
    if (forced_) { rise_windows_ = 0; calm_seconds_ = 0.0; return; }
    const bool over = IsOverloaded();
    if (over) {
        ++rise_windows_;
        calm_seconds_ = 0.0;
    } else {
        rise_windows_ = 0;
        if (last_p95_ms_ < CalmP95Ms) { calm_seconds_ += eval_dt; }
        else { calm_seconds_ = 0.0; }
    }
    if (level_ >= MaxLevel && over) { WarnUnresolved(); }
    else { overload_unresolved_ = false; }

    const bool cooldown_ok = (elapsed_s_ - last_transition_s_) >= MinSecondsBetweenTransitions;
    if (cooldown_ok && over && level_ < MaxLevel && rise_windows_ >= WindowsToRise) {
        TransitionTo(level_ + 1);
    } else if (cooldown_ok && !over && level_ > 0 && calm_seconds_ >= CalmHoldSeconds) {
        TransitionTo(level_ - 1);
    }
}

void LegacyGovernor::TransitionTo(int new_level) {
    level_ = std::max(0, std::min(MaxLevel, new_level));
    last_transition_s_ = elapsed_s_;
    rise_windows_ = 0;
    calm_seconds_ = 0.0;
    ++transition_count_;
    ApplyCapsForLevel(level_);
}

void LegacyGovernor::ApplyCapsForLevel(int level) {
    double scale = 1.0;
    if (level >= 2) { scale = CapScaleLevel2; }
    else if (level == 1) { scale = CapScaleLevel1; }
    const int new_local = (scale == 1.0)
        ? baseline_cap_local_
        : std::max(1, RoundToIntLikeUe(baseline_cap_local_ * scale));
    const int new_global = (scale == 1.0)
        ? baseline_cap_global_
        : std::max(1, RoundToIntLikeUe(baseline_cap_global_ * scale));
    cap_local_ = new_local;
    cap_global_ = new_global;
    // EnforceCaps merges overlapping grains (we model the merge by clamping the
    // tracked grain count to the new target; merge count recorded for evidence).
    // Done in FeedFrame by the caller via legacy model state? Keep merges in model:
    // we track grains via last_grains_ member? Not stored; merged in FeedFrame below.
    vfx_cap_scale_ = (level >= 2) ? VfxCapScaleLevel2 : 1.0;
}

void LegacyGovernor::WarnUnresolved() {
    if (!overload_unresolved_ ||
        (elapsed_s_ - last_unresolved_warn_s_) >= UnresolvedWarnPeriodSeconds) {
        ++unresolved_warnings_;
        last_unresolved_warn_s_ = elapsed_s_;
    }
    overload_unresolved_ = true;
}

void LegacyGovernor::SetForcedLevel(int in_level) {
    if (in_level < 0) { forced_ = false; return; }
    forced_ = true;
    forced_level_ = std::max(0, std::min(MaxLevel, in_level));
    if (forced_level_ != level_) { TransitionTo(forced_level_); }
}

LegacyStats LegacyGovernor::Stats() const {
    LegacyStats s;
    s.level = level_;
    s.transitions = transition_count_;
    s.p95_ms = last_p95_ms_;
    s.window_ms = last_window_ms_;
    s.elapsed_s = elapsed_s_;
    s.grain_merges = grain_merges_;
    s.unresolved_warnings = unresolved_warnings_;
    s.cap_local = cap_local_;
    s.cap_global = cap_global_;
    s.vfx_cap_scale = vfx_cap_scale_;
    s.grains = current_grains_;
    s.vfx_active = current_vfx_;
    s.vfx_cap = baseline_vfx_cap_;
    s.bodies = current_bodies_;
    s.body_cap = body_cap_;
    s.overload_unresolved = overload_unresolved_;
    return s;
}

} // namespace sar
