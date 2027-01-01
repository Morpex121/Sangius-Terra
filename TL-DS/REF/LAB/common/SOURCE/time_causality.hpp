// GRAND-CONVERGENCE-HAIKU-1 · SOURCE/time_causality.hpp · stage 04_TIME
//
// Adaptive time and causality: a portable CPU reference on top of the accepted
// stage-03 package.  No UE, no GPU, no production edits.
//
// Contents:
//   1. Solver-specific h_acc limits (h_acc is NOT universal):
//        decay  y' = -lambda y              (explicit/implicit Euler, RK4, analytic)
//        oscillator y'' + w^2 y = 0         (Verlet, explicit Euler, RK4, analytic)
//        growth y' = +lambda y              (explicit Euler, implicit Euler, analytic)
//        stiff  y' = -y, z' = -L(z - y)     (explicit/implicit Euler, RK4)
//        diffusion u_t = D u_xx (Dirichlet) (explicit Euler, implicit Euler, analytic mode)
//        collision slab [x_lo, x_hi]        (fixed-step sampling vs event-driven/root find)
//   2. Common physical horizon in integer base ticks; local clocks with
//      committed/visible; a deterministic event queue (due, priority, seq),
//      additive-only coalescing, bounded capacity with backpressure;
//      a debt ledger (debt = wall - committed, never wiped); safe exchange
//      points; a scheduler model (8 owners / 4 slots); snapshot/restore with
//      FNV-1a checksum.
//   3. TimeGateway: idempotent exchange at safe points, with a sink callback so
//      that a stage-01 gc2::World transaction can be the only side effect.
//
// Evidence level: standalone CPU (PASS_STANDALONE), no UE/GPU.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <limits>
#include <map>
#include <sstream>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace tc {

using i64 = long long;
static constexpr double kPi = 3.14159265358979323846;

inline bool fin(double x) { return std::isfinite(x); }
inline std::string dv(double v) {
    char b[64];
    std::snprintf(b, sizeof b, "%.17g", v);
    return std::string(b);
}
inline std::string hexd(double x) {
    uint64_t b = 0;
    std::memcpy(&b, &x, sizeof b);
    char buf[32];
    std::snprintf(buf, sizeof buf, "%016llx", (unsigned long long)b);
    return std::string(buf);
}
inline bool unhexd(const std::string& t, double& out) {
    if (t.empty() || t.size() > 16) return false;
    for (char c : t) if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
    char* e = nullptr;
    const unsigned long long b = std::strtoull(t.c_str(), &e, 16);
    if (!e || *e) return false;
    const uint64_t u = (uint64_t)b;
    std::memcpy(&out, &u, sizeof out);
    return true;
}
inline uint64_t fnv1a(const std::string& s) {
    uint64_t h = 1469598103934665603ULL;
    for (unsigned char c : s) { h ^= c; h *= 1099511628211ULL; }
    return h;
}

// =====================================================================
// 1. Solver-specific step limits: h_acc is not universal
// =====================================================================

struct SolverLimit {
    std::string domain, solver, stability;
    double param = 0.0;
    double h_stab_theory = 0.0;
    double h_stab_measured = 0.0;
    double tol = 0.0;
    double h_acc_theory = 0.0;
    double h_acc_measured = 0.0;
    double err_at_hacc = 0.0;
    double err_at_2hacc = 0.0;
    bool stable_at_2hstab = false;
    bool unconditional_stable = false;
    std::string binding, note;
    bool ok = false;
};

// ---- decay: y' = -lambda y -------------------------------------------
inline double exact_decay(double y0, double lambda, double t) { return y0 * std::exp(-lambda * t); }
inline double decay_euler_explicit(double y0, double lambda, double h, int n) {
    double y = y0;
    for (int i = 0; i < n; ++i) y = y * (1.0 - lambda * h);
    return y;
}
inline double decay_euler_implicit(double y0, double lambda, double h, int n) {
    double y = y0;
    for (int i = 0; i < n; ++i) y = y / (1.0 + lambda * h);
    return y;
}
inline double decay_rk4(double y0, double lambda, double h, int n) {
    double y = y0;
    for (int i = 0; i < n; ++i) {
        const double k1 = -lambda * y;
        const double k2 = -lambda * (y + 0.5 * h * k1);
        const double k3 = -lambda * (y + 0.5 * h * k2);
        const double k4 = -lambda * (y + h * k3);
        y += h * (k1 + 2.0 * k2 + 2.0 * k3 + k4) / 6.0;
    }
    return y;
}
// max_t |y_num(t) - exact(t)| over the run, sampled at the step ends
inline double decay_max_err_explicit(double lambda, double T, double h, int* n_out = nullptr) {
    const int n = std::max(1, (int)std::ceil(T / h));
    const double hh = T / (double)n;
    double y = 1.0, e = 0.0;
    for (int i = 1; i <= n; ++i) {
        y = y * (1.0 - lambda * hh);
        e = std::max(e, std::abs(y - std::exp(-lambda * i * hh)));
    }
    if (n_out) *n_out = n;
    return e;
}
inline double decay_max_err_implicit(double lambda, double T, double h) {
    const int n = std::max(1, (int)std::ceil(T / h));
    const double hh = T / (double)n;
    double y = 1.0, e = 0.0;
    for (int i = 1; i <= n; ++i) {
        y = y / (1.0 + lambda * hh);
        e = std::max(e, std::abs(y - std::exp(-lambda * i * hh)));
    }
    return e;
}
// largest h in (lo, hi] with predicate(h) true (predicate monotone true->false)
template <class Pred>
inline double bisect_last_true(Pred pred, double lo, double hi, int iters = 80) {
    if (!pred(lo)) return 0.0;
    for (int i = 0; i < iters; ++i) {
        const double mid = 0.5 * (lo + hi);
        if (pred(mid)) lo = mid; else hi = mid;
    }
    return lo;
}

// ---- growth: y' = +lambda y ------------------------------------------
inline double exact_growth(double y0, double lambda, double t) { return y0 * std::exp(lambda * t); }
inline double growth_euler_explicit(double y0, double lambda, double h, int n) {
    double y = y0;
    for (int i = 0; i < n; ++i) y = y * (1.0 + lambda * h);
    return y;
}
inline double growth_rel_err_explicit(double lambda, double T, double h) {
    const int n = std::max(1, (int)std::ceil(T / h));
    const double hh = T / (double)n;
    const double y = growth_euler_explicit(1.0, lambda, hh, n);
    return std::abs(y - std::exp(lambda * T)) / std::exp(lambda * T);
}
inline double growth_euler_implicit(double y0, double lambda, double h, int n) {
    double y = y0;
    for (int i = 0; i < n; ++i) y = y / (1.0 - lambda * h);
    return y;
}

// ---- oscillator: y'' + w^2 y = 0 -------------------------------------
struct Osc { double x = 0.0, v = 0.0; };
inline double osc_energy(const Osc& o, double w) { return 0.5 * (o.v * o.v + w * w * o.x * o.x); }
inline void osc_verlet_step(Osc& o, double w, double h) {
    const double a = -w * w * o.x;
    const double xn = o.x + o.v * h + 0.5 * a * h * h;
    const double an = -w * w * xn;
    o.v = o.v + 0.5 * (a + an) * h;
    o.x = xn;
}
inline void osc_euler_step(Osc& o, double w, double h) {
    const double xn = o.x + o.v * h;
    const double vn = o.v - w * w * o.x * h;
    o.x = xn; o.v = vn;
}
inline void osc_rk4_step(Osc& o, double w, double h) {
    const double k1x = o.v, k1v = -w * w * o.x;
    const double k2x = o.v + 0.5 * h * k1v, k2v = -w * w * (o.x + 0.5 * h * k1x);
    const double k3x = o.v + 0.5 * h * k2v, k3v = -w * w * (o.x + 0.5 * h * k2x);
    const double k4x = o.v + h * k3v, k4v = -w * w * (o.x + h * k3x);
    o.x += h * (k1x + 2 * k2x + 2 * k3x + k4x) / 6.0;
    o.v += h * (k1v + 2 * k2v + 2 * k3v + k4v) / 6.0;
}
inline double osc_verlet_amp_after(double w, double h, int n) {
    Osc o{1.0, 0.0};
    for (int i = 0; i < n; ++i) osc_verlet_step(o, w, h);
    return std::sqrt(o.x * o.x + (o.v / w) * (o.v / w));
}
inline double osc_euler_amp_after(double w, double h, int n) {
    Osc o{1.0, 0.0};
    for (int i = 0; i < n; ++i) osc_euler_step(o, w, h);
    return std::sqrt(o.x * o.x + (o.v / w) * (o.v / w));
}
inline double osc_rk4_amp_after(double w, double h, int n) {
    Osc o{1.0, 0.0};
    for (int i = 0; i < n; ++i) osc_rk4_step(o, w, h);
    return std::sqrt(o.x * o.x + (o.v / w) * (o.v / w));
}
// max_t |x_num(t) - cos(w t)| for Verlet
inline double osc_verlet_err(double w, double T, double h) {
    const int n = std::max(1, (int)std::ceil(T / h));
    const double hh = T / (double)n;
    Osc o{1.0, 0.0};
    double e = 0.0;
    for (int i = 1; i <= n; ++i) {
        osc_verlet_step(o, w, hh);
        e = std::max(e, std::abs(o.x - std::cos(w * i * hh)));
    }
    return e;
}

// ---- stiff coupling: y' = -y, z' = -L (z - y) -------------------------
struct Stiff { double y = 1.0, z = 0.0; };
inline Stiff stiff_exact(double L, double t) {
    Stiff s;
    s.y = std::exp(-t);
    if (std::abs(L - 1.0) < 1e-12) s.z = t * std::exp(-t);
    else s.z = (L / (L - 1.0)) * (std::exp(-t) - std::exp(-L * t));
    return s;
}
inline void stiff_euler_explicit(Stiff& s, double L, double h) {
    const double yn = s.y - h * s.y;
    const double zn = s.z + h * (-L * (s.z - s.y));
    s.y = yn; s.z = zn;
}
inline void stiff_euler_implicit(Stiff& s, double L, double h) {
    const double yn = s.y / (1.0 + h);
    const double zn = (s.z + h * L * yn) / (1.0 + h * L);
    s.y = yn; s.z = zn;
}
inline void stiff_rk4(Stiff& s, double L, double h) {
    const double k1y = -s.y, k1z = -L * (s.z - s.y);
    const double k2y = -(s.y + 0.5 * h * k1y), k2z = -L * ((s.z + 0.5 * h * k1z) - (s.y + 0.5 * h * k1y));
    const double k3y = -(s.y + 0.5 * h * k2y), k3z = -L * ((s.z + 0.5 * h * k2z) - (s.y + 0.5 * h * k2y));
    const double k4y = -(s.y + h * k3y), k4z = -L * ((s.z + h * k3z) - (s.y + h * k3y));
    s.y += h * (k1y + 2 * k2y + 2 * k3y + k4y) / 6.0;
    s.z += h * (k1z + 2 * k2z + 2 * k3z + k4z) / 6.0;
}
// integrate with any stepper, return final state
template <class Step>
inline Stiff stiff_run(Step step, double L, double T, double h) {
    Stiff s;
    const int n = std::max(1, (int)std::ceil(T / h));
    const double hh = T / (double)n;
    for (int i = 0; i < n; ++i) step(s, L, hh);
    return s;
}

// ---- diffusion: u_t = D u_xx, Dirichlet u_0=u_{N+1}=0 ----------------
inline double diffusion_stab_limit(double dx, double D) { return dx * dx / (2.0 * D); }
inline std::vector<double> diffusion_mode(int n, double dx, double L, int k) {
    std::vector<double> u(n);
    for (int i = 0; i < n; ++i) u[i] = std::sin(k * kPi * (i + 1) * dx / L);
    return u;
}
inline double diffusion_rate(double D, double L, int k) {
    const double kk = k * kPi / L;
    return D * kk * kk;
}
inline void diffusion_step_explicit(std::vector<double>& u, double D, double dx, double h) {
    const double a = D * h / (dx * dx);
    std::vector<double> v(u.size(), 0.0);
    const int n = (int)u.size();
    for (int i = 0; i < n; ++i) {
        const double l = (i > 0) ? u[i - 1] : 0.0;
        const double r = (i + 1 < n) ? u[i + 1] : 0.0;
        v[i] = u[i] + a * (l - 2.0 * u[i] + r);
    }
    u.swap(v);
}
// implicit Euler (I - a L) v = u  with Thomas algorithm
inline void diffusion_step_implicit(std::vector<double>& u, double D, double dx, double h) {
    const int n = (int)u.size();
    const double a = D * h / (dx * dx);
    std::vector<double> c(n, 0.0), d(n, 0.0);
    // tridiagonal: lower -a, diag 1+2a, upper -a
    c[0] = (-a) / (1.0 + 2.0 * a);
    d[0] = u[0] / (1.0 + 2.0 * a);
    for (int i = 1; i < n; ++i) {
        const double den = (1.0 + 2.0 * a) + a * c[i - 1];
        c[i] = (i + 1 < n) ? (-a) / den : 0.0;
        d[i] = (u[i] + a * d[i - 1]) / den;
    }
    std::vector<double> v(n, 0.0);
    v[n - 1] = d[n - 1];
    for (int i = n - 2; i >= 0; --i) v[i] = d[i] - c[i] * v[i + 1];
    u.swap(v);
}
// exact eigenvalue of the *discrete* Dirichlet Laplacian for the sine mode k;
// comparing against it isolates the time-integration error from the O(dx^2)
// spatial discretisation error (which is not a time-stepping error).
inline double diffusion_discrete_rate(double D, double dx, int n, int k) {
    const double s = std::sin(k * kPi / (2.0 * (double)(n + 1)));
    return (4.0 * D / (dx * dx)) * s * s;
}
inline double diffusion_max_err(const std::vector<double>& u, double D, double dx, int k, double t) {
    const int n = (int)u.size();
    const double L = (double)(n + 1) * dx;
    const double f = std::exp(-diffusion_discrete_rate(D, dx, n, k) * t);
    double e = 0.0;
    for (int i = 0; i < n; ++i) {
        const double exact = std::sin(k * kPi * (i + 1) * dx / L) * f;
        e = std::max(e, std::abs(u[i] - exact));
    }
    return e;
}

// ---- collision: thin slab, constant velocity -------------------------
struct SlabHit {
    double t_star = 0.0;
    bool fixed_hit = false;   // fixed-step sampling ever lands inside the slab
    double fixed_contact_time = 0.0;  // first sample at/after the slab entry, -1 if missed
    double root_err = 0.0;
};
inline SlabHit collision_slab(double x0, double v, double x_lo, double x_hi, double h, double T) {
    SlabHit r;
    r.t_star = (x_lo - x0) / v;
    // fixed-step sampling at k*h: hit iff some sample x in [x_lo, x_hi]
    const int n = (int)std::floor(T / h + 1e-12);
    r.fixed_contact_time = -1.0;
    for (int i = 0; i <= n; ++i) {
        const double x = x0 + v * (i * h);
        if (x >= x_lo && x <= x_hi) { r.fixed_hit = true; r.fixed_contact_time = i * h; break; }
    }
    // continuous detection: sign change of (x_lo - x(t)) between samples, then bisection
    double a = 0.0, b = h;
    const int steps = std::max(1, (int)std::floor(T / h + 1e-12));
    for (int i = 0; i < steps; ++i) {
        const double fa = x_lo - (x0 + v * (i * h));
        const double fb = x_lo - (x0 + v * ((i + 1) * h));
        if (fa == 0.0) { a = i * h; b = i * h; break; }
        if ((fa > 0.0) != (fb > 0.0)) { a = i * h; b = (i + 1) * h; break; }
    }
    for (int it = 0; it < 80 && b - a > 1e-15; ++it) {
        const double m = 0.5 * (a + b);
        const double fm = x_lo - (x0 + v * m);
        const double fa = x_lo - (x0 + v * a);
        if ((fa > 0.0) == (fm > 0.0)) a = m; else b = m;
    }
    r.root_err = std::abs(0.5 * (a + b) - r.t_star);
    return r;
}

// ---- analytic advancement: only with proven assumptions --------------
struct AnalyticResult { bool ok = false; double y = 0.0; std::string why; };
struct AnalyticAssumptions {
    bool linear = false;
    bool constant_coeff = true;
    bool no_event_in_horizon = true;
    bool finite_horizon = true;
};
inline AnalyticResult analytic_decay_advance(double y0, double lambda, double t0, double t1,
                                             const AnalyticAssumptions& a) {
    AnalyticResult r;
    if (!a.linear) { r.why = "nonlinear_equation"; return r; }
    if (!a.constant_coeff) { r.why = "coefficient_not_constant"; return r; }
    if (!a.no_event_in_horizon) { r.why = "event_inside_horizon"; return r; }
    if (!a.finite_horizon || !fin(t0) || !fin(t1) || t1 < t0 || !fin(lambda) || !fin(y0)) {
        r.why = "invalid_input"; return r;
    }
    r.ok = true; r.why = "ok";
    r.y = y0 * std::exp(-lambda * (t1 - t0));
    return r;
}
inline AnalyticResult analytic_osc_advance(const Osc& o, double w, double t0, double t1,
                                           const AnalyticAssumptions& a) {
    AnalyticResult r;
    if (!a.linear) { r.why = "nonlinear_equation"; return r; }
    if (!a.constant_coeff) { r.why = "coefficient_not_constant"; return r; }
    if (!a.no_event_in_horizon) { r.why = "event_inside_horizon"; return r; }
    if (!a.finite_horizon || !fin(t0) || !fin(t1) || t1 < t0 || !fin(w) || !fin(o.x) || !fin(o.v)) {
        r.why = "invalid_input"; return r;
    }
    const double dt = t1 - t0;
    const double x = o.x * std::cos(w * dt) + (o.v / w) * std::sin(w * dt);
    r.ok = true; r.why = "ok"; r.y = x;
    return r;
}

// =====================================================================
// 2. Horizon, local clocks, event queue, debt ledger, scheduler
// =====================================================================

struct Horizon {
    i64 ticks = 0;
    double dt_base = 1.0 / 60.0;
    bool advance(i64 d, std::string* why = nullptr) {
        if (!fin(dt_base) || dt_base <= 0.0) { if (why) *why = "invalid_dt_base"; return false; }
        if (d < 0) { if (why) *why = "backward"; return false; }
        if (d > 0 && ticks > std::numeric_limits<i64>::max() - d) {
            if (why) *why = "overflow";
            return false;
        }
        ticks += d; if (why) *why = "ok";
        return true;
    }
    double seconds() const { return (double)ticks * dt_base; }
};

enum EvKind {
    kWake = 0,
    kImpulse = 1,
    kSleep = 2,
    kSetHMax = 3,
    kBoundary = 4,
};

struct Event {
    i64 due = 0;
    int priority = 0;
    uint64_t seq = 0;
    int target = 0;
    int kind = 0;
    double amount = 0.0;
    bool additive = false;
    uint64_t gen = 0;
};

// Deterministic order: (due, priority, seq).  An event is never processed
// while due > now; events at the same tick are ordered by priority then seq.
inline bool event_less(const Event& a, const Event& b) {
    if (a.due != b.due) return a.due < b.due;
    if (a.priority != b.priority) return a.priority < b.priority;
    return a.seq < b.seq;
}

class EventQueue {
public:
    size_t capacity = 1024;
    std::vector<Event> items;
    uint64_t next_seq = 1;
    long long requested = 0, accepted = 0, coalesced = 0, refused_full = 0, refused_invalid = 0,
              popped = 0, stale = 0;

    bool push(Event e, bool* was_coalesced = nullptr) {
        ++requested;
        if (was_coalesced) *was_coalesced = false;
        if (!fin(e.amount)) { ++refused_invalid; return false; }
        if (e.additive) {
            for (auto& it : items) {
                if (it.additive && it.target == e.target && it.kind == e.kind && it.due == e.due &&
                    it.priority == e.priority && it.gen == e.gen) {
                    it.amount += e.amount;
                    if (e.seq != 0 && e.seq < it.seq) it.seq = e.seq;
                    ++coalesced;
                    if (was_coalesced) *was_coalesced = true;
                    return true;
                }
            }
        }
        if (items.size() >= capacity) { ++refused_full; return false; }
        if (e.seq == 0) e.seq = next_seq++;
        items.push_back(e);
        ++accepted;
        return true;
    }

    // earliest event of `target` with due > after (strict), or false
    bool peek_next_for(int target, i64 after, Event& out) const {
        bool found = false;
        for (const auto& e : items) {
            if (e.target != target || e.due <= after) continue;
            if (!found || event_less(e, out)) { out = e; found = true; }
        }
        return found;
    }
    // earliest event of `target` with due <= now
    bool pop_due(int target, i64 now, Event& out) {
        int idx = -1;
        for (int i = 0; i < (int)items.size(); ++i) {
            const auto& e = items[i];
            if (e.target != target || e.due > now) continue;
            if (idx < 0 || event_less(e, items[idx])) idx = i;
        }
        if (idx < 0) return false;
        out = items[idx];
        items[idx] = items.back();
        items.pop_back();
        ++popped;
        return true;
    }
    // earliest event among ALL targets with due <= now
    bool pop_due_any(i64 now, Event& out) {
        int idx = -1;
        for (int i = 0; i < (int)items.size(); ++i) {
            const auto& e = items[i];
            if (e.due > now) continue;
            if (idx < 0 || event_less(e, items[idx])) idx = i;
        }
        if (idx < 0) return false;
        out = items[idx];
        items[idx] = items.back();
        items.pop_back();
        ++popped;
        return true;
    }
    bool has_due_for(int target, i64 horizon) const {
        for (const auto& e : items) if (e.target == target && e.due <= horizon) return true;
        return false;
    }
    size_t size() const { return items.size(); }
    long long accounted() const { return accepted + coalesced + refused_full + refused_invalid; }
};

struct Owner {
    int id = 0;
    std::string name;
    int priority = 0;
    i64 committed = 0;   // physical ticks actually integrated
    i64 visible = 0;     // readable ticks; never > committed
    i64 wall_target = 0; // wall horizon requested for this owner
    i64 h_max = 1;       // solver h_acc in base ticks (>= 1)
    i64 step_cap = 1;    // max ticks per scheduler run (budget)
    bool sleeping = false;
    uint64_t generation = 1;
    double value = 0.0, velocity = 0.0;
    int model = 0;       // 0 = time only, 1 = Verlet oscillator with omega = model_w
    double model_w = 0.0;
    // metrics
    i64 runs = 0, steps = 0, events_applied = 0;
    i64 wait_frames = 0, max_wait_frames = 0, last_run_frame = -1;
    i64 max_step_ticks = 0;
    i64 debt_ticks() const { return wall_target - committed; }
};

struct FrameStats {
    i64 wall = 0;
    int ran = 0;
    int candidates = 0;
    int deferred = 0;
    int deferred_by_deps = 0;
    bool cycle_refused = false;
    std::vector<int> order;
};

struct ReadResult {
    bool ok = false;
    double value = 0.0;
    std::string code;
};

inline ReadResult read_owner(const std::vector<Owner>& owners, int id, i64 tick) {
    ReadResult r;
    if (id < 0 || id >= (int)owners.size()) { r.code = "bad_owner"; return r; }
    if (tick < 0) { r.code = "invalid_tick"; return r; }
    if (tick > owners[id].visible) { r.code = "future_read_refused"; return r; }
    r.ok = true; r.code = "ok"; r.value = owners[id].value;
    return r;
}

inline double percentile_nearest_rank(std::vector<i64> v, double q) {
    if (v.empty()) return 0.0;
    std::sort(v.begin(), v.end());
    long long rank = (long long)std::ceil(q * (double)v.size());
    if (rank < 1) rank = 1;
    if (rank > (long long)v.size()) rank = (long long)v.size();
    return (double)v[(size_t)(rank - 1)];
}

// Debt ledger for one owner: debt = wall - committed.  Debt is never cleared
// without a physical step; crossing the cap is a recorded refusal, not a reset.
class DebtLedger {
public:
    i64 cap_ticks = 1 << 30;
    i64 wall = 0, committed = 0;
    std::vector<i64> samples;
    long long refusals = 0, frames = 0;
    i64 debt() const { return wall - committed; }
    void note_frame(i64 wall_delta, i64 processed) {
        ++frames;
        wall += wall_delta;
        committed += processed;
        const i64 d = wall - committed;
        samples.push_back(d);
        if (d > cap_ticks) ++refusals;
    }
    double p95() const { return percentile_nearest_rank(samples, 0.95); }
};

// ---- TimeGateway: idempotent exchange at safe points -----------------
class TimeGateway {
public:
    std::map<std::pair<i64, uint64_t>, double> applied;  // (tick, seq) -> amount
    long long applied_count = 0, replay_count = 0, refused_count = 0, conflict_count = 0;

    // Safe exchange point: both participants are committed AND visible at tick.
    // The sink (e.g. a gc2::World transaction) is the ONLY side effect; if it
    // refuses, no state changes and no record is stored.
    bool exchange(std::vector<Owner>& owners, int from, int to, i64 tick, double amount, uint64_t seq,
                  const std::function<bool(double)>& sink, std::string* why = nullptr) {
        auto refuse = [&](const char* c) {
            ++refused_count;
            if (why) *why = c;
            return false;
        };
        if (from < 0 || to < 0 || from >= (int)owners.size() || to >= (int)owners.size() || from == to)
            return refuse("bad_owner");
        if (!fin(amount) || amount == 0.0) return refuse("invalid_amount");
        if (tick < 0) return refuse("invalid_tick");
        const Owner& a = owners[from];
        const Owner& b = owners[to];
        if (a.committed != tick || a.visible != tick || b.committed != tick || b.visible != tick)
            return refuse("not_safe_point");
        const auto key = std::make_pair(tick, seq);
        auto it = applied.find(key);
        if (it != applied.end()) {
            if (it->second == amount) {
                ++replay_count;
                if (why) *why = "replay";
                return true;
            }
            ++conflict_count;
            return refuse("conflict");
        }
        if (!sink(amount)) return refuse("sink_refused");
        owners[from].value -= amount;
        owners[to].value += amount;
        applied[key] = amount;
        ++applied_count;
        if (why) *why = "ok";
        return true;
    }
};

// ---- scheduler model: 8 owners / 4 slots, phases, deps ---------------
class TimeGraph {
public:
    double dt_base = 1.0 / 60.0;
    std::vector<Owner> owners;
    std::vector<std::vector<int>> deps;  // deps[i] = prerequisites of i (must commit first)
    EventQueue queue;
    TimeGateway gateway;
    int slots = 4;
    bool aging = true;
    int aging_period = 2;
    i64 frame_ticks = 1;
    i64 horizon = 0;
    i64 frame = 0;
    i64 debt_cap = 1 << 30;
    long long overload_frames = 0, deferred_total = 0, max_concurrent = 0, slot_violations = 0;
    long long cycle_refusals = 0, wake_count = 0, cycle_checked = 0;
    std::vector<std::vector<i64>> debt_samples;  // [owner][frame]
    std::vector<std::vector<int>> frame_order;   // per frame run order
    std::map<i64, int> applied_at_tick;          // last apply tick per owner (for tests)
    std::vector<std::tuple<int, i64, int, double>> event_log;  // (owner, tick, kind, amount)
    std::vector<std::tuple<int, i64, i64>> step_log;           // (owner, start, end) per frame

    bool valid_config() const { return fin(dt_base) && dt_base > 0.0 && slots >= 1 && aging_period >= 1 && frame_ticks > 0; }

    int add_owner(const std::string& name, int priority, i64 h_max, i64 step_cap) {
        Owner o;
        o.id = (int)owners.size();
        o.name = name;
        o.priority = priority;
        o.h_max = std::max<i64>(1, h_max);
        o.step_cap = std::max<i64>(1, step_cap);
        owners.push_back(o);
        deps.emplace_back();
        debt_samples.emplace_back();
        return o.id;
    }
    void add_dep(int of, int on) {  // `of` depends on `on`
        if (of >= 0 && of < (int)deps.size() && on >= 0 && on < (int)deps.size() && of != on)
            deps[of].push_back(on);
    }

    // DFS cycle search; returns nodes of the first cycle found (non-empty = cyclic)
    std::vector<int> find_cycle() const {
        const int n = (int)owners.size();
        std::vector<int> color(n, 0), stack, cyc;
        std::function<bool(int)> dfs = [&](int u) -> bool {
            color[u] = 1; stack.push_back(u);
            for (int d : deps[u]) {
                if (d < 0 || d >= n) continue;
                if (color[d] == 0) { if (dfs(d)) return true; }
                else if (color[d] == 1) {
                    cyc.clear();
                    bool in = false;
                    for (int v : stack) { if (v == d) in = true; if (in) cyc.push_back(v); }
                    return true;
                }
            }
            stack.pop_back(); color[u] = 2;
            return false;
        };
        for (int i = 0; i < n; ++i) if (color[i] == 0 && dfs(i)) break;
        return cyc;
    }
    bool topological(std::vector<int>& order) const {
        const int n = (int)owners.size();
        std::vector<int> indeg(n, 0);
        for (int i = 0; i < n; ++i) for (int d : deps[i]) if (d >= 0 && d < n) ++indeg[i];
        std::vector<int> ready;
        for (int i = 0; i < n; ++i) if (indeg[i] == 0) ready.push_back(i);
        order.clear();
        while (!ready.empty()) {
            std::sort(ready.begin(), ready.end());
            const int u = ready.front();
            ready.erase(ready.begin());
            order.push_back(u);
            for (int v = 0; v < n; ++v) {
                for (int d : deps[v]) if (d == u) { if (--indeg[v] == 0) ready.push_back(v); }
            }
        }
        return (int)order.size() == n;
    }

    void apply_event(Owner& o, const Event& e) {
        if (e.gen != 0 && e.gen != o.generation) { ++queue.stale; return; }
        switch (e.kind) {
            case kWake: o.sleeping = false; break;
            case kImpulse: o.value += e.amount; break;
            case kSleep: o.sleeping = true; break;
            case kSetHMax: o.h_max = std::max<i64>(1, (i64)std::llround(e.amount)); break;
            case kBoundary: break;
            default: break;
        }
        ++o.events_applied;
        applied_at_tick[o.id] = o.committed;
        event_log.emplace_back(o.id, o.committed, e.kind, e.amount);
    }

    void integrate_step(Owner& o, i64 ticks) {
        if (o.model == 1 && o.model_w > 0.0) {
            Osc s{o.value, o.velocity};
            osc_verlet_step(s, o.model_w, (double)ticks * dt_base);
            o.value = s.x; o.velocity = s.v;
        }
        step_log.emplace_back(o.id, o.committed, o.committed + ticks);
        if ((i64)ticks > o.max_step_ticks) o.max_step_ticks = ticks;
        ++o.steps;
    }

    void run_owner(int id) {
        Owner& o = owners[id];
        ++o.runs;
        o.last_run_frame = frame;
        Event ev;
        int guard = 0;
        // step_cap is the per-run tick budget (a slot's work budget for this owner);
        // h_max is the solver-specific max step inside the run.
        i64 budget = o.step_cap;
        while (o.committed < o.wall_target && budget > 0 && guard++ < 200000) {
            // 1) apply everything due at the current committed tick
            bool any = false;
            while (queue.pop_due(o.id, o.committed, ev)) { apply_event(o, ev); any = true; }
            // a sleeping owner only keeps running if an event inside this target will wake it
            if (o.sleeping && !queue.has_due_for(o.id, o.wall_target)) break;
            if (o.committed >= o.wall_target) break;
            // 2) step, but never step over the next event due tick
            i64 lim = std::min({o.h_max, budget, o.wall_target - o.committed});
            if (queue.peek_next_for(o.id, o.committed, ev) && ev.due < o.committed + lim)
                lim = ev.due - o.committed;
            if (lim <= 0) {
                if (!any) break;
                continue;
            }
            integrate_step(o, lim);
            o.committed += lim;
            budget -= lim;
        }
        while (queue.pop_due(o.id, o.committed, ev)) apply_event(o, ev);
        o.visible = o.committed;
    }

    FrameStats run_frame(i64 wall_delta) {
        FrameStats st;
        if (!valid_config()) { st.cycle_refused = true; return st; }
        if (wall_delta < 0) { st.cycle_refused = true; return st; }
        ++cycle_checked;
        const std::vector<int> cyc = find_cycle();
        if (!cyc.empty()) { ++cycle_refusals; st.cycle_refused = true; return st; }
        ++frame;
        step_log.clear();
        if (horizon > std::numeric_limits<i64>::max() - wall_delta) { st.cycle_refused = true; return st; }
        horizon += wall_delta;
        for (auto& o : owners) o.wall_target = horizon;

        // wake sleeping owners only when an external event is due inside the horizon
        for (auto& o : owners) {
            if (o.sleeping && queue.has_due_for(o.id, horizon)) ++wake_count;
        }

        std::vector<int> cand;
        for (int i = 0; i < (int)owners.size(); ++i) {
            const Owner& o = owners[i];
            if (o.committed < o.wall_target) {
                if (!o.sleeping || queue.has_due_for(o.id, horizon)) cand.push_back(i);
            }
        }
        st.candidates = (int)cand.size();
        auto eff = [&](int i) {
            int p = owners[i].priority;
            if (aging) p -= (int)(owners[i].wait_frames / (i64)aging_period);
            return p;
        };
        std::sort(cand.begin(), cand.end(), [&](int a, int b) {
            const int pa = eff(a), pb = eff(b);
            if (pa != pb) return pa < pb;
            if (owners[a].wait_frames != owners[b].wait_frames) return owners[a].wait_frames > owners[b].wait_frames;
            return a < b;
        });

        std::vector<int> picked;
        bool progress = true;
        while ((int)picked.size() < slots && progress) {
            progress = false;
            for (int i : cand) {
                if (std::find(picked.begin(), picked.end(), i) != picked.end()) continue;
                bool deps_ok = true;
                for (int d : deps[i]) {
                    if (d < 0 || d >= (int)owners.size()) continue;
                    if (owners[d].committed < owners[d].wall_target &&
                        std::find(picked.begin(), picked.end(), d) == picked.end()) { deps_ok = false; break; }
                }
                if (!deps_ok) continue;
                picked.push_back(i);
                progress = true;
                break;
            }
        }
        for (int i : picked) run_owner(i);
        st.ran = (int)picked.size();
        st.order = picked;
        if ((int)picked.size() > slots) ++slot_violations;
        if ((long long)picked.size() > max_concurrent) max_concurrent = (long long)picked.size();
        frame_order.push_back(picked);

        for (int i = 0; i < (int)owners.size(); ++i) {
            Owner& o = owners[i];
            const bool ran = std::find(picked.begin(), picked.end(), i) != picked.end();
            if (!ran && o.committed < o.wall_target) {
                ++o.wait_frames;
                if (o.wait_frames > o.max_wait_frames) o.max_wait_frames = o.wait_frames;
                ++st.deferred;
                ++deferred_total;
                bool dep_blocked = false;
                for (int d : deps[i]) if (d >= 0 && d < (int)owners.size() && owners[d].committed < owners[d].wall_target) dep_blocked = true;
                if (dep_blocked) ++st.deferred_by_deps;
            } else if (ran) {
                o.wait_frames = 0;
            }
            const i64 dbt = std::max<i64>(0, o.wall_target - o.committed);
            debt_samples[i].push_back(dbt);
            if (dbt > debt_cap) ++overload_frames;
        }
        st.wall = horizon;
        return st;
    }

    double worst_debt() const {
        i64 m = 0;
        for (const auto& o : owners) m = std::max(m, std::max<i64>(0, o.wall_target - o.committed));
        return (double)m;
    }

    // ---- snapshot / restore (exact, checksummed) ------------------------
    std::string snapshot() const {
        std::ostringstream o;
        o << "TC-SNAP v1\n";
        o << hexd(dt_base) << ' ' << slots << ' ' << (aging ? 1 : 0) << ' ' << aging_period
          << ' ' << frame_ticks << ' ' << horizon << ' ' << frame << ' ' << debt_cap << '\n';
        o << overload_frames << ' ' << deferred_total << ' ' << max_concurrent << ' ' << slot_violations
          << ' ' << cycle_refusals << ' ' << wake_count << ' ' << cycle_checked << '\n';
        o << owners.size() << '\n';
        for (const auto& x : owners) {
            o << x.id << ' ' << x.priority << ' ' << x.committed << ' ' << x.visible << ' ' << x.wall_target
              << ' ' << x.h_max << ' ' << x.step_cap << ' ' << (x.sleeping ? 1 : 0) << ' ' << x.generation
              << ' ' << hexd(x.value) << ' ' << hexd(x.velocity) << ' ' << x.model << ' ' << hexd(x.model_w)
              << ' ' << x.runs << ' ' << x.steps << ' ' << x.events_applied << ' ' << x.wait_frames
              << ' ' << x.max_wait_frames << ' ' << x.last_run_frame << ' ' << x.max_step_ticks << '\n';
        }
        o << deps.size() << '\n';
        for (const auto& d : deps) {
            o << d.size();
            for (int v : d) o << ' ' << v;
            o << '\n';
        }
        o << queue.capacity << ' ' << queue.next_seq << ' ' << queue.requested << ' ' << queue.accepted << ' '
          << queue.coalesced << ' ' << queue.refused_full << ' ' << queue.refused_invalid << ' ' << queue.popped
          << ' ' << queue.stale << ' ' << queue.items.size() << '\n';
        for (const auto& e : queue.items) {
            o << e.due << ' ' << e.priority << ' ' << e.seq << ' ' << e.target << ' ' << e.kind << ' '
              << hexd(e.amount) << ' ' << (e.additive ? 1 : 0) << ' ' << e.gen << '\n';
        }
        o << gateway.applied_count << ' ' << gateway.replay_count << ' ' << gateway.refused_count << ' '
          << gateway.conflict_count << ' ' << gateway.applied.size() << '\n';
        for (const auto& kv : gateway.applied) {
            o << kv.first.first << ' ' << kv.first.second << ' ' << hexd(kv.second) << '\n';
        }
        o << debt_samples.size() << '\n';
        for (const auto& ds : debt_samples) {
            o << ds.size();
            for (i64 v : ds) o << ' ' << v;
            o << '\n';
        }
        const std::string body = o.str();
        std::ostringstream f;
        f << body << "FNV " << fnv1a(body) << '\n';
        return f.str();
    }

    bool restore(const std::string& text, std::string& err) {
        const size_t p = text.rfind("\nFNV ");
        if (p == std::string::npos) { err = "no_checksum"; return false; }
        const std::string body = text.substr(0, p + 1);
        const size_t q = text.find('\n', p + 1);
        if (q == std::string::npos || q + 1 != text.size()) { err = "trailing_data"; return false; }
        const std::string tail = text.substr(p + 5, q - (p + 5));
        char* endp = nullptr;
        const unsigned long long hv = std::strtoull(tail.c_str(), &endp, 10);
        if (!endp || *endp || (uint64_t)hv != fnv1a(body)) { err = "bad_checksum"; return false; }
        std::istringstream in(body);
        std::string tag, ver;
        if (!(in >> tag) || tag != "TC-SNAP" || !(in >> ver) || ver != "v1") { err = "bad_header"; return false; }
        TimeGraph g;
        int ag = 1;
        std::string s_dt, s_val, s_vel, s_w;
        if (!(in >> s_dt >> g.slots >> ag >> g.aging_period >> g.frame_ticks >> g.horizon >> g.frame >> g.debt_cap)) {
            err = "header"; return false;
        }
        if (!unhexd(s_dt, g.dt_base)) { err = "dt_hex"; return false; }
        g.aging = (ag != 0);
        if (!(in >> g.overload_frames >> g.deferred_total >> g.max_concurrent >> g.slot_violations
                 >> g.cycle_refusals >> g.wake_count >> g.cycle_checked)) { err = "counters"; return false; }
        size_t n = 0;
        if (!(in >> n)) { err = "owners"; return false; }
        g.owners.clear(); g.debt_samples.clear();
        for (size_t i = 0; i < n; ++i) {
            Owner x; int sl = 0;
            if (!(in >> x.id >> x.priority >> x.committed >> x.visible >> x.wall_target >> x.h_max >> x.step_cap
                     >> sl >> x.generation >> s_val >> s_vel >> x.model >> s_w >> x.runs >> x.steps
                     >> x.events_applied >> x.wait_frames >> x.max_wait_frames >> x.last_run_frame
                     >> x.max_step_ticks)) { err = "owner_row"; return false; }
            x.sleeping = (sl != 0);
            if (!unhexd(s_val, x.value) || !unhexd(s_vel, x.velocity) || !unhexd(s_w, x.model_w)) {
                err = "owner_hex"; return false;
            }
            g.owners.push_back(x);
            g.debt_samples.emplace_back();
        }
        size_t nd = 0;
        if (!(in >> nd)) { err = "deps"; return false; }
        g.deps.clear();
        for (size_t i = 0; i < nd; ++i) {
            size_t k = 0;
            if (!(in >> k)) { err = "dep_row"; return false; }
            std::vector<int> d(k);
            for (size_t j = 0; j < k; ++j) if (!(in >> d[j])) { err = "dep_val"; return false; }
            g.deps.push_back(d);
        }
        size_t nq = 0;
        std::string s_amt;
        if (!(in >> g.queue.capacity >> g.queue.next_seq >> g.queue.requested >> g.queue.accepted >>
                 g.queue.coalesced >> g.queue.refused_full >> g.queue.refused_invalid >> g.queue.popped >>
                 g.queue.stale >> nq)) { err = "queue"; return false; }
        g.queue.items.clear();
        for (size_t i = 0; i < nq; ++i) {
            Event e; int ad = 0;
            if (!(in >> e.due >> e.priority >> e.seq >> e.target >> e.kind >> s_amt >> ad >> e.gen)) {
                err = "event_row"; return false;
            }
            if (!unhexd(s_amt, e.amount)) { err = "event_hex"; return false; }
            e.additive = (ad != 0);
            g.queue.items.push_back(e);
        }
        size_t na = 0;
        if (!(in >> g.gateway.applied_count >> g.gateway.replay_count >> g.gateway.refused_count >>
                 g.gateway.conflict_count >> na)) { err = "gateway"; return false; }
        for (size_t i = 0; i < na; ++i) {
            i64 tk = 0; uint64_t sq = 0;
            double a = 0.0;
            if (!(in >> tk >> sq >> s_amt) || !unhexd(s_amt, a)) { err = "gateway_hex"; return false; }
            g.gateway.applied[std::make_pair(tk, sq)] = a;
        }
        size_t nds = 0;
        if (!(in >> nds)) { err = "samples"; return false; }
        g.debt_samples.clear();
        for (size_t i = 0; i < nds; ++i) {
            size_t k = 0;
            if (!(in >> k)) { err = "sample_row"; return false; }
            std::vector<i64> ds(k);
            for (size_t j = 0; j < k; ++j) if (!(in >> ds[j])) { err = "sample_val"; return false; }
            g.debt_samples.push_back(ds);
        }
        *this = std::move(g);
        err = "ok";
        return true;
    }
};

// ---- phase graph / sync contracts ------------------------------------
struct PhaseNode {
    int layer = 0;
    std::string name;
    std::vector<int> systems;
    std::string contract;
};

inline std::vector<PhaseNode> default_phase_graph() {
    return {
        {0, "P0_ingest", {}, "queue events sorted by (due, priority, seq); due <= now only"},
        {1, "P1_wake", {}, "sleeping owner wakes only on an event with due <= horizon"},
        {2, "P2_local_integrate", {0, 1, 2, 3, 4, 5, 6, 7}, "<= slots owners per frame; step <= h_max; never step over an event due tick"},
        {3, "P3_publish_visible", {0, 1, 2, 3, 4, 5, 6, 7}, "visible := committed; reads above visible refused"},
        {4, "P4_safe_exchange", {}, "exchange only when every participant committed == visible == tick; idempotent (tick, seq)"},
        {5, "P5_debt_commit", {}, "debt = wall - committed; never wiped; p95 recorded; cap exceeded is a refusal"},
    };
}

inline std::vector<std::pair<std::string, std::string>> default_sync_contracts() {
    return {
        {"no_future_read", "read(owner, tick) refused when tick > owner.visible (T09)"},
        {"exact_event_due", "event applied only at tick == due; never early, never late (T10/T13)"},
        {"event_not_lost_on_rate_change", "changing h_max does not touch the queue (T12)"},
        {"queue_bounded_backpressure", "capacity full -> refused_full counted, queued sum preserved (T11)"},
        {"additive_only_coalescing", "only additive events with equal (target,kind,due,priority,gen) coalesce (T11)"},
        {"debt_never_wiped", "debt = wall - committed; no reset without a physical step (T15/T18)"},
        {"no_phantom_clock", "committed <= wall for every owner and frame (T18)"},
        {"safe_exchange_point", "exchange refused unless committed == visible == tick for all participants (T21)"},
        {"exchange_idempotent", "same (tick, seq) replays once; different amount -> conflict (T21/T26)"},
        {"transaction_is_only_side_effect", "sink refusal leaves time state unchanged (T26)"},
        {"dependency_cycle_refused", "cycle in deps -> frame refused, no budget spent (T17)"},
        {"slots_8_systems_4_slots", "at most slots owners run per frame (T16/T18)"},
        {"starvation_bounded_with_aging", "aging raises a waiting owner; max wait bounded (T19)"},
        {"stop_resume_exact", "snapshot/restore reproduces the uninterrupted run byte-for-byte (T20)"},
    };
}

}  // namespace tc
