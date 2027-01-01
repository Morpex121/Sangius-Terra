// GRAND-CONVERGENCE-HAIKU-1 · SOURCE/perf_baseline.hpp · stage 05_PERFORMANCE
//
// Portable CPU models of the three role-separated policies of the base mirror.
// They are MODEL_ONLY ports of constants/logic, not UE subsystems:
//
//   SIM-LOAD (World/SimLoadGovernor.*)  - budgets simulation:
//       p95 window (2 s, >=8 samples, <=2048), rise after 2 overloaded
//       evaluations, fall after 8 s calm, >=3 s between transitions,
//       level 0..3, caps 1 -> 1/2 -> 1/4, VFX scale 0.5 at level >= 2,
//       LiquidStepBudget(load,debt,frame,age) = 12 / 6 / 3.
//   ARS (ARS/ArsSpatialPolicy.h)       - owns VISUAL residency only:
//       tiers None/Near/Mid/Far by distance, hysteresis ratio 1.15,
//       dwell 0.2 s, per-tier budgets; never changes physics or sleep.
//   SAR (ARS/ArsContracts.h FSarSample) - observes only:
//       bounded queue (64), max age 2 s, latest sample; NO setter for any
//       level (compile-time: Observer has no Governor reference).
//
// No global owner is introduced here.  The contract table is returned by
// role_contracts() and checked by TESTS/perf_active_tests.cpp.
// Evidence level: standalone CPU (PASS_STANDALONE), no UE/GPU.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <deque>
#include <string>
#include <vector>

namespace simload {

struct Sample {
    double t = 0.0;   // model seconds
    double ms = 0.0;  // frame time, ms
};

class Governor {
public:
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

    // Feed one frame sample in model time; advances model clock by ms/1000.
    void feed_frame_ms(double ms) {
        if (!(ms >= 0.0) || !std::isfinite(ms)) { ++rejected; return; }
        samples_.push_back(Sample{now_, ms});
        now_ += ms / 1000.0;
        while ((int)samples_.size() > MaxWindowSamples) samples_.pop_front();
        // time window: keep the last WindowSeconds, but never fewer than MinWindowFrames
        while (samples_.size() > (size_t)MinWindowFrames && samples_.front().t < now_ - WindowSeconds)
            samples_.pop_front();
        last_p95_ = p95();
        if (now_ - last_eval_ >= EvalIntervalSeconds - 1e-12) {
            evaluate(now_ - last_eval_);
            last_eval_ = now_;
        }
    }

    double p95() const {
        if (samples_.empty()) return 0.0;
        std::vector<double> v;
        v.reserve(samples_.size());
        for (const auto& s : samples_) v.push_back(s.ms);
        std::sort(v.begin(), v.end());
        int idx = (int)std::ceil(0.95 * (double)v.size()) - 1;
        if (idx < 0) idx = 0;
        if (idx >= (int)v.size()) idx = (int)v.size() - 1;
        return v[(size_t)idx];
    }

    // Overload triggers from the base source (any): p95 > budget, bodies > budget,
    // grains > 90% of the DATA cap, VFX pool filled.
    bool overloaded() const {
        if (last_p95_ > FrameBudgetMs) return true;
        if (bodies_ > body_budget_) return true;
        if (data_cap_ > 0 && grains_ > (int)std::lround(GrainPressureFraction * data_cap_)) return true;
        if (vfx_cap_ > 0 && vfx_ >= vfx_cap_) return true;
        return false;
    }

    void evaluate(double dt) {
        (void)dt;
        if (forced_ >= 0) { if (level_ != forced_) { level_ = forced_; ++transitions_; } return; }
        const bool over = overloaded();
        if (over) {
            calm_since_ = -1.0;
            if (++over_streak_ >= WindowsToRise) {
                over_streak_ = 0;
                if (level_ < MaxLevel && now_ - last_transition_ >= MinSecondsBetweenTransitions) {
                    level_++;
                    last_transition_ = now_;
                    ++transitions_;
                }
            }
            return;
        }
        over_streak_ = 0;
        if (last_p95_ >= CalmP95Ms || level_ == 0) { calm_since_ = -1.0; return; }
        if (calm_since_ < 0.0) { calm_since_ = now_; return; }
        if (now_ - calm_since_ >= CalmHoldSeconds && now_ - last_transition_ >= MinSecondsBetweenTransitions) {
            level_--;
            last_transition_ = now_;
            calm_since_ = -1.0;
            ++transitions_;
        }
    }

    void set_forced_level(int l) { forced_ = (l < 0) ? -1 : std::min(l, MaxLevel); }
    void set_grains(int g) { grains_ = g; }
    void set_data_cap(int c) { data_cap_ = c; }
    void set_bodies(int b) { bodies_ = b; }
    void set_body_budget(int b) { body_budget_ = b; }
    void set_vfx(int v, int cap) { vfx_ = v; vfx_cap_ = cap; }

    int level() const { return level_; }
    double last_p95_ms() const { return last_p95_; }
    int transitions() const { return transitions_; }
    int sample_count() const { return (int)samples_.size(); }
    double now() const { return now_; }
    int rejected_samples() const { return rejected; }

    static int liquid_step_budget(int load, double debt_s, double frame_s, bool age_debt) {
        if (!(debt_s >= 0.0 && frame_s > 0.0) || !std::isfinite(debt_s + frame_s) || load < 0 || load > MaxLevel)
            return 0;
        int tier = std::min(load, 2);
        if (age_debt && debt_s >= 2.0 * frame_s) tier = std::max(0, tier - 1);
        if (age_debt && debt_s >= 8.0 * frame_s) tier = 0;
        return tier == 0 ? 12 : (tier == 1 ? 6 : 3);
    }

    static int available_cut_chips(int load, int bodies, int budget) {
        return std::clamp(budget - bodies - 2, 0, std::max(0, 2 - load));
    }

    // Caps ladder: 0 original, 1 half, 2/3 quarter; VFX scale 0.5 at level >= 2.
    static int cap_local(int level, int base) { return level <= 0 ? base : (level == 1 ? base / 2 : base / 4); }
    static int cap_global(int level, int base) { return level <= 0 ? base : (level == 1 ? base / 2 : base / 4); }
    static double vfx_cap_scale(int level) { return level >= 2 ? 0.5 : 1.0; }

private:
    std::deque<Sample> samples_;
    double now_ = 0.0, last_eval_ = 0.0, last_p95_ = 0.0;
    double calm_since_ = -1.0, last_transition_ = -1e9;
    int level_ = 0, forced_ = -1, transitions_ = 0, over_streak_ = 0;
    int grains_ = 0, data_cap_ = 0, bodies_ = 0, body_budget_ = 1000000, vfx_ = 0, vfx_cap_ = 0;
    int rejected = 0;
};

}  // namespace simload

namespace ars {

enum class Tier { None = 0, Near = 1, Mid = 2, Far = 3 };

struct Caps {
    double NearCm = 3000.0;
    double MidCm = 9000.0;
    double FarCm = 16000.0;
    double HysteresisRatio = 1.15;
    double DwellSeconds = 0.2;
    int NearBudget = 256;
    int MidBudget = 512;
    int FarBudget = 1024;
};

struct Entity {
    double x = 0, y = 0, z = 0;
    Tier tier = Tier::None;
    Tier pending = Tier::None;
    double pending_time = 0.0;
};

// Visual residency only: it never touches physics, sleep, or simulation levels.
class Residency {
public:
    explicit Residency(const Caps& c = Caps()) : caps_(c) {}

    int add(double x, double y, double z) {
        entities_.push_back(Entity{x, y, z, Tier::None, Tier::None, 0.0});
        return (int)entities_.size() - 1;
    }
    int count() const { return (int)entities_.size(); }

    Tier desired(double dist) const {
        if (dist <= caps_.NearCm) return Tier::Near;
        if (dist <= caps_.MidCm) return Tier::Mid;
        if (dist <= caps_.FarCm) return Tier::Far;
        return Tier::None;
    }

    // Hysteresis: leaving the current tier needs the distance to exceed the
    // boundary by HysteresisRatio; dwell is required before any transition.
    Tier desired_with_hysteresis(Tier cur, double dist) const {
        const double h = caps_.HysteresisRatio;
        switch (cur) {
            case Tier::Near: return dist <= caps_.NearCm * h ? Tier::Near : desired(dist);
            case Tier::Mid:
                if (dist > caps_.NearCm * h && dist <= caps_.MidCm * h) return Tier::Mid;
                return desired(dist);
            case Tier::Far:
                if (dist > caps_.MidCm * h && dist <= caps_.FarCm * h) return Tier::Far;
                return desired(dist);
            case Tier::None:
            default: return desired(dist);
        }
    }

    // One tick: camera position, delta seconds.  Returns number of transitions.
    int tick(double camx, double camy, double camz, double dt) {
        int changed = 0;
        for (auto& e : entities_) {
            const double dx = e.x - camx, dy = e.y - camy, dz = e.z - camz;
            const double dist = std::sqrt(dx * dx + dy * dy + dz * dz);
            const Tier want = desired_with_hysteresis(e.tier, dist);
            if (want == e.tier) { e.pending = want; e.pending_time = 0.0; continue; }
            if (e.pending != want) { e.pending = want; e.pending_time = 0.0; }
            e.pending_time += dt;
            if (e.pending_time >= caps_.DwellSeconds) {
                // budget: do not exceed the target tier's budget
                const int cur = count_tier(want);
                const int cap = tier_budget(want);
                if (want == Tier::None || cur < cap) {
                    e.tier = want;
                    e.pending_time = 0.0;
                    ++changed;
                }
            }
        }
        transitions_ += changed;
        return changed;
    }

    int count_tier(Tier t) const {
        int n = 0;
        for (const auto& e : entities_) if (e.tier == t) ++n;
        return n;
    }
    int transitions() const { return transitions_; }
    int tier_budget(Tier t) const {
        switch (t) {
            case Tier::Near: return caps_.NearBudget;
            case Tier::Mid: return caps_.MidBudget;
            case Tier::Far: return caps_.FarBudget;
            case Tier::None:
            default: return 0;
        }
    }
    // Visual-only contract: no API exists to change physics/sleep/sim level.
    bool owns_physics() const { return false; }

private:
    Caps caps_;
    std::vector<Entity> entities_;
    int transitions_ = 0;
};

}  // namespace ars

namespace sar {

struct Sample {
    double timestamp_s = -1.0;
    double gpu_ms = -1.0;
    double cpu_ms = -1.0;
    bool valid = false;
};

// Observe-only bounded queue.  There is deliberately no setter for any level:
// SAR can never change ARS residency or SIM-LOAD budget.
class Observer {
public:
    static constexpr int MaxQueue = 64;
    static constexpr double MaxSampleAgeS = 2.0;

    bool observe(const Sample& s, double now_s) {
        if (!s.valid || !(s.timestamp_s >= 0.0) || !(s.gpu_ms >= 0.0) || !(s.cpu_ms >= 0.0) ||
            !std::isfinite(s.timestamp_s + s.gpu_ms + s.cpu_ms)) {
            ++rejected_;
            return false;
        }
        if (now_s - s.timestamp_s > MaxSampleAgeS) { ++stale_; return false; }
        if (has_latest_ && s.timestamp_s <= latest_.timestamp_s) { ++rejected_; return false; }
        queue_.push_back(s);
        while ((int)queue_.size() > MaxQueue) queue_.pop_front();
        latest_ = s;
        has_latest_ = true;
        ++accepted_;
        return true;
    }
    const Sample* latest() const { return has_latest_ ? &latest_ : nullptr; }
    int size() const { return (int)queue_.size(); }
    int accepted() const { return accepted_; }
    int rejected() const { return rejected_; }
    int stale() const { return stale_; }
    double latest_gpu_ms() const { return has_latest_ ? latest_.gpu_ms : -1.0; }
    // Observability only: no effect on any policy.
    bool affects_policy() const { return false; }

private:
    std::deque<Sample> queue_;
    Sample latest_{};
    bool has_latest_ = false;
    int accepted_ = 0, rejected_ = 0, stale_ = 0;
};

}  // namespace sar

// Role contract table (checked by tests): exactly one owner per concern.
inline std::vector<std::string> role_contracts() {
    return {
        "ARS: owns visual residency only (tiers, hysteresis, dwell, visual budgets); owns_physics=false",
        "SAR: observes only; bounded queue 64, max age 2 s; no setter for level/residency; affects_policy=false",
        "SIM-LOAD: owns the simulation budget level (p95 window, hysteresis ladder 0..3, caps, LiquidStepBudget)",
        "active_set.hpp: MODEL_ONLY cost comparison; introduces no global owner",
        "sph_perf.hpp: MODEL_ONLY SPH kernel layouts; no owner of residency or budget",
        "no component may set another component's state except SIM-LOAD caps through its public ladder",
    };
}
