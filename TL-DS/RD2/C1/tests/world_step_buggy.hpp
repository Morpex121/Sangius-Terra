// world_step.hpp -- MODEL_ONLY reconstruction (TL-RD-BASE.zip / profile A was NOT supplied).
// Two independent semantics over the same Params (integer units, exact rational time):
//
//   1) stepped_sim : tick-by-tick dynamics, tick = p.tick days; each tick executes
//                    event-check -> flow -> clamp.  `steps` = executed ticks.
//   2) event_sim   : closed-form transitions between the nearest events
//                    (event instant T, or the horizon H if it comes first).
//                    `steps` = number of closed-form transitions applied
//                    (each event transition and each constant-rate segment counts 1).
//
// Tie rule (documented assumption): the external event at instant T is applied BEFORE the
// flow of the tick/segment that starts at T.  An observer returning exactly at H == T
// therefore sees the POST-event state (grant delivered).  Both semantics use the same tie
// rule, so any state divergence (stock/spilled/unmet/depleted/dep_time) would be a real bug;
// `steps` is expected to differ.
#pragma once

#include "world_econ.hpp"
#include <string>
#include <stdexcept>

namespace c1 {

struct RegionState {
    int64_t stock = 0;       // units
    int64_t spilled = 0;     // units lost to capacity overflow
    int64_t unmet = 0;       // units of demand that could not be served
    bool depleted = false;   // stock hit 0 with unsatisfied demand at least once
    Rat dep_time{};          // exact instant of FIRST exhaustion (valid iff depleted)
    int64_t steps = 0;       // ticks (stepped) or closed-form transitions (event-driven)
};

// ------------------------- shared primitive: one constant-rate segment -------------------------
// Exhaustion = FIRST instant at which stock reaches exactly 0; dep_time is recorded then,
// whether or not demand went unsatisfied afterwards. `unmet` accumulates the unsatisfied part.
inline void apply_segment(RegionState& s, const Params& p, const Rat& t0, const Rat& dur, int64_t rate_per_day) {
    Rat amount = Rat::mul_int(dur, rate_per_day);
    if (!amount.is_int())
        throw std::runtime_error("apply_segment: non-integer quantity (integrality precondition violated)");
    int64_t delta = amount.n;

    if (delta >= 0) {
        int64_t raw = s.stock + delta;
        if (raw > p.cap) { s.stock = p.cap; /* BUG A: spill not accounted */ }
        else { s.stock = raw; }
    } else {
        int64_t need = -delta;
        if (s.stock > need) {
            s.stock -= need;
        } else if (s.stock == need) {
            // reaches zero exactly at the end of the segment
            s.stock = 0;
            if (!s.depleted) { s.depleted = true; s.dep_time = Rat::add(t0, dur); }
        } else {
            s.unmet += (need - s.stock);
            if (!s.depleted) {
                s.depleted = true;
                s.dep_time = Rat::add(t0, Rat(s.stock, -rate_per_day));
            }
            s.stock = 0;
        }
    }
}

inline void apply_grant(RegionState& s, const Params& p) {
    int64_t raw = s.stock + p.grant;
    if (raw > p.cap) { s.stock = p.cap; /* BUG A: spill not accounted */ }
    else { s.stock = raw; }
}

// ------------------------- 1) stepped (tick) semantics -------------------------
inline RegionState stepped_sim(const Params& p, const Rat& H) {
    if (Rat::cmp(H, Rat(0)) < 0) throw std::runtime_error("stepped_sim: negative horizon");
    // horizon must be a rational multiple of the tick
    Rat ratio; ratio.set((__int128)H.n * p.tick.d, (__int128)H.d * p.tick.n);
    if (!ratio.is_int()) throw std::runtime_error("stepped_sim: horizon not on tick grid");
    int64_t N = ratio.n;

    RegionState s;
    s.stock = p.stock0;
    for (int64_t j = 0; j < N; ++j) {
        Rat t0 = Rat::mul_int(p.tick, j);
        if (Rat::cmp(t0, p.event_time) == 0) apply_grant(s, p);
        int64_t rate_day = (Rat::cmp(t0, p.event_time) < 0) ? p.net_before() : p.net_after();
        apply_segment(s, p, t0, p.tick, rate_day);
        ++s.steps;
    }
    // Tie rule: an observer returning exactly at the event instant T sees the POST-event state,
    // so the grant is applied at the boundary H == T as well.
    /* BUG B: boundary grant dropped at H == T */
    return s;
}

// ------------------------- 2) event-driven (closed-form) semantics -------------------------
// Transitions at the NEAREST event boundary: the horizon H, the external event instant T,
// the exact instant the stock reaches capacity (r > 0), and the exact instant the stock
// reaches zero (r < 0).  Every segment is evaluated in closed form, so the algorithm never
// visits intermediate days.  `steps` = number of closed-form transitions applied, including
// the discrete grant transition.
inline RegionState event_sim(const Params& p, const Rat& H) {
    RegionState s;
    s.stock = p.stock0;
    const Rat T = p.event_time;
    Rat t(0);
    /* BUG C: uses the post-event rate from t=0 whenever H >= T (nearest event ignored) */
    int64_t rate = (Rat::cmp(H, T) >= 0) ? p.net_after() : p.net_before();

    for (;;) {
        if (Rat::cmp(t, H) >= 0) break;

        // boundary at which the active rate changes: T if still before it (and within H), else H
        Rat seg_end = H;
        if (Rat::cmp(t, T) < 0 && Rat::cmp(T, H) < 0) seg_end = T;

        // internal event inside (t, seg_end): capacity hit (rate > 0) or exhaustion (rate < 0)
        Rat stop = seg_end;
        bool internal = false;
        if (rate > 0 && s.stock < p.cap) {
            Rat cand = Rat::add(t, Rat(p.cap - s.stock, rate));
            if (Rat::cmp(cand, seg_end) < 0) { stop = cand; internal = true; }
        } else if (rate < 0 && s.stock > 0) {
            Rat cand = Rat::add(t, Rat(s.stock, -rate));
            if (Rat::cmp(cand, seg_end) < 0) { stop = cand; internal = true; }
        }

        apply_segment(s, p, t, Rat::sub(stop, t), rate);
        ++s.steps;
        t = stop;

        if (internal) continue;                 // continue in the same rate regime
        if (Rat::cmp(t, T) == 0 && Rat::cmp(t, H) < 0) {
            apply_grant(s, p);                  // discrete event at T (tie rule: before [T, ...) flow)
            ++s.steps;
            rate = p.net_after();
            continue;
        }
        if (Rat::cmp(t, T) == 0 && Rat::cmp(t, H) == 0) {
            // observer returns exactly at the event instant: sees POST-event state
            apply_grant(s, p);
            ++s.steps;
            break;
        }
        // t == H
        break;
    }
    return s;
}

// ------------------------- comparison helpers -------------------------
struct Divergence {
    bool differ = false;
    std::string field;
    std::string stepped_val;
    std::string event_val;
    std::string horizon;
};

inline std::string i64s(int64_t v) { return std::to_string(v); }

inline Divergence first_divergence(const RegionState& a, const RegionState& b, const std::string& Hstr) {
    Divergence d;
    auto chk = [&](const char* f, const std::string& x, const std::string& y) {
        if (!d.differ && x != y) {
            d.differ = true; d.field = f; d.stepped_val = x; d.event_val = y; d.horizon = Hstr;
        }
    };
    chk("stock", i64s(a.stock), i64s(b.stock));
    chk("spilled", i64s(a.spilled), i64s(b.spilled));
    chk("unmet", i64s(a.unmet), i64s(b.unmet));
    chk("depleted", a.depleted ? "true" : "false", b.depleted ? "true" : "false");
    if (a.depleted && b.depleted) chk("dep_time", a.dep_time.str(), b.dep_time.str());
    return d;
}

// Sweep every tick-grid horizon up to Hmax (inclusive) and report the FIRST physical
// divergence (stock/spilled/unmet/depleted/dep_time).  `steps` is NOT compared here.
inline Divergence sweep_first_divergence(const Params& p, int64_t Hmax) {
    for (int64_t j = 0; j * p.tick.n <= Hmax * p.tick.d; ++j) {
        Rat H = Rat::mul_int(p.tick, j);
        if (Rat::cmp(H, Rat(Hmax)) > 0) break;
        RegionState a = stepped_sim(p, H);
        RegionState b = event_sim(p, H);
        Divergence d = first_divergence(a, b, H.str());
        if (d.differ) return d;
    }
    return Divergence{};
}

// Sweep the same grid, but compare the FULL state including `steps` (algorithmic cost).
// The first entry is expected to be at the first positive grid horizon with field="steps"
// and identical physical quantities.
inline Divergence sweep_first_any_diff(const Params& p, int64_t Hmax) {
    for (int64_t j = 0; j * p.tick.n <= Hmax * p.tick.d; ++j) {
        Rat H = Rat::mul_int(p.tick, j);
        if (Rat::cmp(H, Rat(Hmax)) > 0) break;
        RegionState a = stepped_sim(p, H);
        RegionState b = event_sim(p, H);
        Divergence d = first_divergence(a, b, H.str());
        if (d.differ) return d;
        if (a.steps != b.steps) {
            Divergence s; s.differ = true; s.field = "steps";
            s.stepped_val = std::to_string(a.steps);
            s.event_val = std::to_string(b.steps);
            s.horizon = H.str();
            return s;
        }
    }
    return Divergence{};
}

} // namespace c1
