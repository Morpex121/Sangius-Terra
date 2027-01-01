// Standalone (no UE) canonical rune model for stage 08_RUNES.
// All constants are transcribed from the pinned repo SHA 2a91c99cdcac42816d200b64bc389c4cb889eeca:
//   CANON.md sections 6-7, project/Source/Game/Runes/{RuneCastSpeed.h,RuneEffects.h,
//   FieldState.h,RunePhysicsTypes.h}, project/Source/Game/World/WorldRulesData.h,
//   project/Source/Game/Physics/EMTuning.h, project/Documentation/data/runes.csv.
// Nothing here is claimed as UE runtime output: this is a CPU/standalone model.
#pragma once
#include <array>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>
#include "rune_canon_generated.hpp"

namespace rune {

using rune_canon::Ch_temperature; using rune_canon::Ch_light_flux; using rune_canon::Ch_entropy;
using rune_canon::Ch_velocity; using rune_canon::Ch_life_force; using rune_canon::Ch_memory;
using rune_canon::Ch_gravity_z; using rune_canon::Ch_resistance; using rune_canon::Ch_time_rate;
using rune_canon::Ch_space_distortion; using rune_canon::Ch_void; using rune_canon::Ch_charge;
using rune_canon::Ch_death_force; using rune_canon::Ch_random_shift; using rune_canon::Ch_normal_target;
constexpr int NC = rune_canon::kChannelCount;

// ---- CANON section 7: resonance (non-depleting counter, +1 per rune) --------
constexpr double kResonanceBase = 10.0;
constexpr double kResonancePerRune = 1.0;
constexpr int kAbsoluteMaxChain = 15;                     // RuneEffects.h Resonance_MaxChainLength
constexpr double kCastUnlockResonance = 100.0;            // WorldRulesData.h
constexpr double kRitualUnlockResonance = 200.0;          // WorldRulesData.h
constexpr double kLongChainResonance = 400.0;             // WorldRulesData.h
constexpr double kImpulseVoidPerRune = 0.01;              // WorldRulesData.h
constexpr double kCastVoidPerRune = 0.02;                 // WorldRulesData.h
constexpr double kRitualVoidPerRune = 0.05;               // WorldRulesData.h

// ---- magnitude bounds (RuneEffectSolver.cpp ValidateChain) ------------------
constexpr double kMagMin = 0.1, kMagMax = 10.0;

// ---- field caps (FieldState.h Clamp, RunePhysicsTypes.h, EMTuning.h) --------
constexpr double kTimeRateMin = 0.0, kTimeRateMax = 2.0, kTimeRateGuard = 1e-4;
constexpr double kVoidMax = 1000.0;                       // LOG-42
constexpr double kChargeMax = 1000.0;                     // EMTuning::ElectricPotentialLimit
constexpr double kStdGravity = 9.81;                      // PhysicalUnits::StandardGravity
constexpr double kMaxVelocityDelta = 30.0;                // RunePhysicsTypes MaxVelocityDeltaMs
constexpr double kMaxGravityDelta = 30.0;                 // MaxGravityDeltaMs2
constexpr double kGravityStatusSeconds = 3.0;             // GravityStatusSeconds
constexpr double kFixedStepSeconds = 1.0 / 60.0;

// ---- void price (RuneEffects.h Mechanic 2) — BALANCE-labelled in source ----
constexpr double kVoidGainPerCast = 0.2;
constexpr double kVoidOverloadSurcharge = 0.3;
constexpr double kVoidDecayTau = 10.0;

// ---- material reference profiles (FieldState.h EnvNorm, granite anchor) -----
constexpr double kStoneRho = 2700.0;   // kg/m^3  (Granite, materials.csv:1052)
constexpr double kStoneCp = 769.0;     // J/(kg K)

// PROPOSED-BALANCE (NOT canon): repeat attenuation is not numerically fixed in
// CANON.md ("убывающая сила, растущая точность"). Default 1.0 = canon-neutral.
constexpr double kRepeatAttenuationDefault = 1.0;

enum class Speed { None, Impulse, Cast, Ritual };

struct Limits {
    int impulseMax = 3, castMax = 0, ritualMax = 0;
    bool ritualUnlocked = false, menuUnlocked = false;
    int maxChain() const { return std::max(impulseMax, std::max(castMax, ritualMax)); }
};

inline Limits MakeLimits(double resonance) {
    Limits L;
    if (resonance < kCastUnlockResonance)      { L.impulseMax = 3; L.castMax = 0;  L.ritualMax = 0; }
    else if (resonance < kRitualUnlockResonance){ L.impulseMax = 4; L.castMax = 5;  L.ritualMax = 0; }
    else if (resonance < kLongChainResonance)  { L.impulseMax = 5; L.castMax = 10; L.ritualMax = 15;
                                                 L.ritualUnlocked = true; L.menuUnlocked = true; }
    else                                       { L.impulseMax = 6; L.castMax = 12; L.ritualMax = 15;
                                                 L.ritualUnlocked = true; L.menuUnlocked = true; }
    return L;
}

inline Speed ResolveSpeed(int chainLength, const Limits& L, bool requestRitual = false) {
    if (chainLength <= 0 || chainLength > L.maxChain()) return Speed::None;
    if (requestRitual && L.ritualUnlocked && chainLength <= L.ritualMax) return Speed::Ritual;
    if (chainLength <= L.impulseMax) return Speed::Impulse;
    if (L.castMax > 0 && chainLength <= L.castMax) return Speed::Cast;
    if (L.ritualUnlocked && chainLength <= L.ritualMax) return Speed::Ritual;
    return Speed::None;
}

inline double VoidPerRune(Speed s) {
    switch (s) {
        case Speed::Impulse: return kImpulseVoidPerRune;
        case Speed::Cast:    return kCastVoidPerRune;
        case Speed::Ritual:  return kRitualVoidPerRune;
        default:             return 0.0;
    }
}

struct FieldState {
    double ch[NC];
    double vx = 0.0, vy = 0.0, vz = 0.0;
    double thermalShock = 0.0;
    bool shockRequested = false;
    double shockMultiplier = 1.0;

    FieldState() { reset(); }
    void reset() {
        for (int i = 0; i < NC; ++i) ch[i] = 0.0;
        ch[Ch_temperature] = 293.15;
        ch[Ch_entropy] = 0.5;
        ch[Ch_life_force] = 0.5;
        ch[Ch_death_force] = 0.5;
        ch[Ch_gravity_z] = -kStdGravity;
        ch[Ch_time_rate] = 1.0;
        vx = vy = vz = 0.0; thermalShock = 0.0; shockRequested = false; shockMultiplier = 1.0;
    }
    // FieldState::Clamp (FieldState.h:102-115) + RunePhysicsTuning::TimeRateClamp
    void clamp() {
        auto c01 = [](double v){ return v < 0.0 ? 0.0 : (v > 1.0 ? 1.0 : v); };
        ch[Ch_entropy] = c01(ch[Ch_entropy]);
        ch[Ch_life_force] = c01(ch[Ch_life_force]);
        ch[Ch_death_force] = c01(ch[Ch_death_force]);
        ch[Ch_resistance] = c01(ch[Ch_resistance]);
        ch[Ch_memory] = c01(ch[Ch_memory]);
        ch[Ch_space_distortion] = c01(ch[Ch_space_distortion]);
        if (ch[Ch_temperature] < 0.0) ch[Ch_temperature] = 0.0;
        if (ch[Ch_charge] > kChargeMax) ch[Ch_charge] = kChargeMax;
        if (ch[Ch_charge] < -kChargeMax) ch[Ch_charge] = -kChargeMax;
        if (ch[Ch_void] < 0.0) ch[Ch_void] = 0.0;
        if (ch[Ch_void] > kVoidMax) ch[Ch_void] = kVoidMax;
        if (ch[Ch_time_rate] < kTimeRateMin) ch[Ch_time_rate] = kTimeRateMin;
        if (ch[Ch_time_rate] > kTimeRateMax) ch[Ch_time_rate] = kTimeRateMax;
    }
    bool finite() const {
        for (int i = 0; i < NC; ++i) if (!std::isfinite(ch[i])) return false;
        return std::isfinite(vx) && std::isfinite(vy) && std::isfinite(vz) &&
               std::isfinite(thermalShock) && std::isfinite(shockMultiplier);
    }
    double speed() const { return std::sqrt(vx*vx + vy*vy + vz*vz); }
};

struct RuneInstance { int id = 0; double magnitude = 1.0; };

struct CastResult {
    bool accepted = false;
    Speed speed = Speed::None;
    double voidCost = 0.0;
    double resonanceBefore = 0.0, resonanceAfter = 0.0;
    std::string reject;
};

// id <-> name lookup (accepts registry and CANON spellings)
inline int FindRune(const std::string& name) {
    for (int i = 0; i < rune_canon::kRuneCount; ++i)
        if (name == rune_canon::kTable[i].registry_name || name == rune_canon::kTable[i].canon_name)
            return i;
    return -1;
}

inline bool ValidateChain(const std::vector<RuneInstance>& chain, std::string* why = nullptr) {
    auto fail = [&](const char* m){ if (why) *why = m; return false; };
    if (chain.empty() || static_cast<int>(chain.size()) > kAbsoluteMaxChain)
        return fail("chain length outside 1..15");
    for (const auto& r : chain) {
        if (r.id < 0 || r.id >= rune_canon::kRuneCount) return fail("rune id out of range");
        if (!std::isfinite(r.magnitude)) return fail("non-finite magnitude");
        if (r.magnitude < kMagMin || r.magnitude > kMagMax) return fail("magnitude outside 0.1..10");
    }
    return true;
}

// Channel-wise application of one rune with magnitude. Velocity delta goes along
// the cast direction (unit vector; default +X, as in the UE preview registry).
// Returns number of previously seen occurrences of this rune id in `seen`.
inline int ApplyRuneDelta(FieldState& S, int id, double mag, double dx, double dy, double dz,
                          double repeatAttenuation = kRepeatAttenuationDefault,
                          int priorOccurrences = 0) {
    const auto& row = rune_canon::kTable[id];
    const double atten = (priorOccurrences > 0) ? std::pow(repeatAttenuation, priorOccurrences) : 1.0;
    const double m = mag * atten;
    for (int c = 0; c < NC; ++c) {
        if (c == Ch_velocity) continue;
        S.ch[c] += row.delta[c] * m;
    }
    const double dv = row.delta[Ch_velocity] * m;
    S.vx += dv * dx; S.vy += dv * dy; S.vz += dv * dz;
    return priorOccurrences + 1;
}

// Cap single-cast velocity/gravity deltas (RunePhysicsTypes.h).
inline void CapCastDeltas(FieldState& S, const FieldState& before) {
    double dvx = S.vx - before.vx, dvy = S.vy - before.vy, dvz = S.vz - before.vz;
    double dv = std::sqrt(dvx*dvx + dvy*dvy + dvz*dvz);
    if (dv > kMaxVelocityDelta) {
        double k = kMaxVelocityDelta / dv, sc = S.speed(), old = before.speed();
        S.vx = before.vx + dvx * k; S.vy = before.vy + dvy * k; S.vz = before.vz + dvz * k;
        (void)sc; (void)old;
    }
    double dg = S.ch[Ch_gravity_z] - before.ch[Ch_gravity_z];
    if (dg > kMaxGravityDelta) S.ch[Ch_gravity_z] = before.ch[Ch_gravity_z] + kMaxGravityDelta;
    if (dg < -kMaxGravityDelta) S.ch[Ch_gravity_z] = before.ch[Ch_gravity_z] - kMaxGravityDelta;
}

inline int RunLengthOf(const std::vector<RuneInstance>& chain) {
    return static_cast<int>(chain.size());
}

// Apply a chain. clampEach=false (MODEL default) = CANON additive model with one
// clamp at chain end; clampEach=true = sensitivity variant used to show
// saturation order-dependence.
inline CastResult ApplyChain(FieldState& S, const std::vector<RuneInstance>& chain,
                             double& resonance, bool requestRitual = false,
                             double dx = 1.0, double dy = 0.0, double dz = 0.0,
                             bool clampEach = false, double repeatAttenuation = kRepeatAttenuationDefault) {
    CastResult R;
    R.resonanceBefore = resonance;
    std::string why;
    if (!ValidateChain(chain, &why)) { R.reject = why; R.resonanceAfter = resonance; return R; }
    if (!S.finite()) { R.reject = "non-finite field state"; R.resonanceAfter = resonance; return R; }
    const Limits L = MakeLimits(resonance);
    const int len = RunLengthOf(chain);
    const Speed sp = ResolveSpeed(len, L, requestRitual);
    if (sp == Speed::None) {
        R.reject = "chain exceeds resonance limits";
        R.resonanceAfter = resonance;
        return R;
    }
    const FieldState before = S;
    std::array<int, rune_canon::kRuneCount> seen{};
    for (const auto& r : chain) {
        int prior = seen[r.id];
        seen[r.id] = ApplyRuneDelta(S, r.id, r.magnitude, dx, dy, dz, repeatAttenuation, prior);
        if (clampEach) S.clamp();
    }
    CapCastDeltas(S, before);
    S.clamp();
    R.voidCost = VoidPerRune(sp) * static_cast<double>(len);
    S.ch[Ch_void] += R.voidCost;
    S.clamp();
    // CANON section 7: resonance never decreases, +1 per rune in the chain.
    resonance += kResonancePerRune * len;
    R.accepted = true; R.speed = sp; R.resonanceAfter = resonance;
    return R;
}

// Resonance seed line: V(t+dt) = (V(t) + gains) * exp(-dt / tau)
inline double StepVoidPrice(double voidEnergy, double gains, double dt) {
    return (voidEnergy + gains) * std::exp(-dt / kVoidDecayTau);
}

// Pair clock: one multiplier per process step = min(TimeRate of both ends)
inline double PairClock(double a, double b) { return std::min(a, b); }
inline double SafeDivideByTimeRate(double v, double rate) {
    return v / std::max(rate, kTimeRateGuard);
}

inline std::array<double, NC> ChannelDeltas(const std::vector<RuneInstance>& chain) {
    std::array<double, NC> d{}; d.fill(0.0);
    for (const auto& r : chain)
        for (int c = 0; c < NC; ++c) d[c] += rune_canon::kTable[r.id].delta[c] * r.magnitude;
    return d;
}

// Sensible-heat ledger using the granite anchor profile (EnvNorm::StoneAnchor).
// Returns Joules for a body of volume V m^3 whose temperature rises by dT K.
inline double SensibleHeatJ(double volumeM3, double dT, double rho = kStoneRho, double cp = kStoneCp) {
    return volumeM3 * rho * cp * dT;
}

} // namespace rune
