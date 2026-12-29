// BASELINE_MODEL: standalone port of the historical Sangius Terra SIM-LOAD-C2
// governor policy (Game/Source/Game/World/SimLoadGovernor.h/.cpp at committed
// Game snapshot). Pure policy model, NO UE runtime and NOT the original runtime.
// Provenance: Reference/Game/Game/Source/Game/World/SimLoadGovernor.h/.cpp
// and Reference/Game/Game/Source/Game/World/simload-gates.json (SIMLOAD-C/C2).
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace sar {

struct LegacyStats {
    int level = 0;
    int transitions = 0;
    double p95_ms = 0.0;
    double window_ms = 0.0;
    double elapsed_s = 0.0;
    int grain_merges = 0;
    int unresolved_warnings = 0;
    int cap_local = 512;
    int cap_global = 4096;
    double vfx_cap_scale = 1.0;
    int grains = 0;
    int vfx_active = 0;
    int vfx_cap = 3000;
    int bodies = 0;
    int body_cap = 350;
    bool overload_unresolved = false;
};

struct LegacyInput {
    double frame_ms = 0.0;
    int grains = 0;
    int vfx_active = 0;
    int bodies = 0;
    bool has_frame = true;
};

class LegacyGovernor {
public:
    // Historical constants from SIM-LOAD-C2.
    static constexpr double FrameBudgetMs = 33.3;
    static constexpr double CalmP95Ms = 28.0;
    static constexpr double WindowSeconds = 2.0;
    static constexpr int MinWindowFrames = 8;
    static constexpr int MaxWindowSamples = 2048;
    static constexpr double EvalIntervalSeconds = 0.25;
    static constexpr int WindowsToRise = 2;
    static constexpr double CalmHoldSeconds = 8.0;
    static constexpr double MinSecondsBetweenTransitions = 3.0;
    static constexpr int MaxLevel = 3;
    static constexpr double GrainPressureFraction = 0.9;
    static constexpr double CapScaleLevel1 = 0.5;
    static constexpr double CapScaleLevel2 = 0.25;
    static constexpr double VfxCapScaleLevel2 = 0.5;
    static constexpr double UnresolvedWarnPeriodSeconds = 5.0;

    explicit LegacyGovernor(int baseline_cap_local = 512, int baseline_cap_global = 4096,
                            int baseline_vfx_cap = 3000, int body_cap = 350);

    void FeedFrameMs(double frame_ms, int grains, int vfx_active, int bodies);
    void SetForcedLevel(int level);

    LegacyStats Stats() const;
    int Level() const { return level_; }
    double P95Ms() const { return last_p95_ms_; }
    int TransitionCount() const { return transition_count_; }
    uint64_t LevelHash() const { return level_hash_; }

private:
    void PushSample(double frame_ms);
    double ComputeWindowP95Ms(int& out_samples, double& out_window_ms) const;
    void EvaluateWindow(double eval_dt);
    bool IsOverloaded() const;
    void TransitionTo(int level);
    void ApplyCapsForLevel(int level);
    void WarnUnresolved();

    int baseline_cap_local_ = 512;
    int baseline_cap_global_ = 4096;
    int baseline_vfx_cap_ = 3000;
    int body_cap_ = 350;
    int cap_local_ = 512;
    int cap_global_ = 4096;
    int level_ = 0;
    int transition_count_ = 0;
    double last_p95_ms_ = 0.0;
    double last_window_ms_ = 0.0;
    double elapsed_s_ = 0.0;
    double last_transition_s_ = 0.0;
    double last_eval_s_ = 0.0;
    double last_unresolved_warn_s_ = -1e9;
    std::vector<double> sample_ms_;
    std::vector<double> sample_time_s_;
    int sample_head_ = 0;
    int sample_count_ = 0;
    int rise_windows_ = 0;
    double calm_seconds_ = 0.0;
    int grain_merges_ = 0;
    int unresolved_warnings_ = 0;
    double vfx_cap_scale_ = 1.0;
    bool overload_unresolved_ = false;
    int current_grains_ = 0;
    int current_vfx_ = 0;
    int current_bodies_ = 0;
    bool forced_ = false;
    int forced_level_ = 0;
    uint64_t level_hash_ = 1469598103934665603ULL;
};

} // namespace sar
