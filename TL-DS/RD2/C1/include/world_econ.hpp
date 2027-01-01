// world_econ.hpp -- MODEL_ONLY reconstruction (TL-RD-BASE.zip / profile A was NOT supplied).
// Self-contained minimal economy model for the C1 "region without player" experiment.
// NOT the verified profile A base; see REPORT.md.
//
// Units: stock/spilled/unmet/grant = integer "units" (ед.);
//        inflow/consume = units per game day; time = game days (exact rationals);
//        all arithmetic is exact integer/rational (no floating point).
#pragma once

#include <cstdint>
#include <string>
#include <stdexcept>
#include <algorithm>

namespace c1 {

// ------------------------------- exact rational -------------------------------
inline int64_t gcd128(__int128 a, __int128 b) {
    if (a < 0) a = -a;
    if (b < 0) b = -b;
    while (b) { __int128 t = a % b; a = b; b = t; }
    return (int64_t)a;
}

struct Rat {
    int64_t n = 0, d = 1; // d > 0, gcd(|n|,d) = 1

    Rat() = default;
    Rat(int64_t v) : n(v), d(1) {}
    Rat(int64_t num, int64_t den) { set((__int128)num, (__int128)den); }

    void set(__int128 num, __int128 den) {
        if (den == 0) throw std::runtime_error("Rat: zero denominator");
        if (den < 0) { num = -num; den = -den; }
        int64_t g = gcd128(num, den);
        if (g == 0) g = 1;
        num /= g; den /= g;
        if (num > INT64_MAX || num < INT64_MIN || den > INT64_MAX)
            throw std::runtime_error("Rat: overflow");
        n = (int64_t)num; d = (int64_t)den;
    }

    static Rat add(const Rat& a, const Rat& b) {
        Rat r; r.set((__int128)a.n * b.d + (__int128)b.n * a.d, (__int128)a.d * b.d); return r;
    }
    static Rat sub(const Rat& a, const Rat& b) {
        Rat r; r.set((__int128)a.n * b.d - (__int128)b.n * a.d, (__int128)a.d * b.d); return r;
    }
    static Rat mul_int(const Rat& a, int64_t k) {
        Rat r; r.set((__int128)a.n * k, a.d); return r;
    }
    static Rat div_int(const Rat& a, int64_t k) {
        if (k == 0) throw std::runtime_error("Rat: div by zero");
        Rat r; r.set((__int128)a.n, (__int128)a.d * k); return r;
    }
    static int cmp(const Rat& a, const Rat& b) {
        __int128 l = (__int128)a.n * b.d, r = (__int128)b.n * a.d;
        return l < r ? -1 : (l > r ? 1 : 0);
    }
    bool is_int() const { return d == 1; }
    // canonical text: integer | finite decimal (when d = 2^a * 5^b) | "n/d"
    std::string str() const {
        if (d == 1) return std::to_string(n);
        int64_t dd = d, a = 0, b = 0;
        while (dd % 2 == 0) { dd /= 2; ++a; }
        while (dd % 5 == 0) { dd /= 5; ++b; }
        if (dd != 1) return std::to_string(n) + "/" + std::to_string(d);
        int64_t k = std::max(a, b);
        __int128 scale = 1;
        for (int64_t i = 0; i < k; ++i) scale *= 10;
        __int128 scaled = (__int128)n * scale / d;
        bool neg = scaled < 0;
        if (neg) scaled = -scaled;
        std::string s = std::to_string((long long)scaled);
        while ((int64_t)s.size() <= k) s.insert(s.begin(), '0');
        std::string out = s.substr(0, s.size() - k) + "." + s.substr(s.size() - k);
        while (out.back() == '0') out.pop_back();
        if (out.back() == '.') out.pop_back();
        return neg ? "-" + out : out;
    }
    double approx() const { return (double)n / (double)d; }
};

// ------------------------------- model parameters -------------------------------
struct Params {
    std::string name;
    int64_t stock0  = 0;   // initial stock (units)
    int64_t cap     = 0;   // storage capacity (units)
    int64_t inflow0 = 0;   // inflow before the event (units/day)
    int64_t inflow1 = 0;   // inflow after the event (units/day)
    int64_t consume = 0;   // consumption (units/day, constant)
    int64_t grant   = 0;   // one-time external delivery at the event instant (units)
    Rat     event_time;    // external event instant T (days since absence start)
    Rat     tick;          // stepped-simulation tick length (days); must divide T and grid

    int64_t net_before() const { return inflow0 - consume; }
    int64_t net_after()  const { return inflow1 - consume; }
};

// S1: integer event day 183; tick = 1 day; pure integer quantities.
//     net before = -60/day -> exhaustion exactly at day 100 (6000/60);
//     grant 2500 at 183 -> stock 2500; net after = +60/day -> 13420 at day 365 -> spill 1420.
inline Params scenario_S1() {
    Params p;
    p.name = "S1_event_183";
    p.stock0 = 6000; p.cap = 12000;
    p.inflow0 = 100; p.inflow1 = 220; p.consume = 160;
    p.grant = 2500; p.event_time = Rat(183); p.tick = Rat(1);
    return p;
}

// S2: event at the exact midpoint 182.5 d of a 365-day absence; tick = 0.5 d; rates even.
//     net before = -60/day -> exhaustion exactly at day 100 (grid point);
//     grant 2500 at 182.5 -> stock 2500; net after = +60/day -> 13450 at 365 -> spill 1450.
inline Params scenario_S2() {
    Params p;
    p.name = "S2_event_182_5_early_exhaust";
    p.stock0 = 6000; p.cap = 12000;
    p.inflow0 = 100; p.inflow1 = 220; p.consume = 160;
    p.grant = 2500; p.event_time = Rat(365, 2); p.tick = Rat(1, 2);
    return p;
}

// S3: event at the midpoint 182.5 d; overflow at the grant, then a LATE exhaustion
//     exactly at day 332.5 (grid point), unmet persists to day 365.
//     net before = +20/day -> 8000+3650 = 11650; grant 2500 -> 14150 > 12000 -> spill 2150;
//     net after = -80/day -> 12000/80 = 150 d -> exhaustion at 332.5.
inline Params scenario_S3() {
    Params p;
    p.name = "S3_event_182_5_late_exhaust";
    p.stock0 = 8000; p.cap = 12000;
    p.inflow0 = 180; p.inflow1 = 80; p.consume = 160;
    p.grant = 2500; p.event_time = Rat(365, 2); p.tick = Rat(1, 2);
    return p;
}

inline const char* model_tag() { return "MODEL_ONLY:base_absent:reconstruction_v1"; }

} // namespace c1
