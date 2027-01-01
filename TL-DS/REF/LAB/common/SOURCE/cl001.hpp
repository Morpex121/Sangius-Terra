// GRAND-CONVERGENCE-HAIKU-1 · SOURCE/cl001.hpp · stage 05_PERFORMANCE
//
// Portable CPU reproduction of the WaterSph full path (base-repro
// Runes/WaterSphCore.cpp: ComputeDensityPressure -> CFL substeps -> StepForces
// -> ResolveCells -> StepSleep) and the CL-001 task ("REST remainder after
// 600 steps").  MODEL_ONLY: this is not the UE core and does not edit it.
//
// Sleep criteria are copied UNCHANGED from the base:
//   SleepEnergyJ=50 J, SleepFramesRequired=30, SleepCooldownFrames=60,
//   MicroSpeedCmS=1 cm/s, WakeImpactSpeedCmS=100 cm/s,
//   BoundaryRestitution=0.2 for real impacts only (WATER-2-FIX wall rule:
//   closing speed < 100 cm/s -> sticky e=0, so a supported grain reaches
//   v=0 and can sleep; the old always-bounce rule had a reflection fixed
//   point e*g*dt/(1+e)=2.72 cm/s > 1 cm/s and REST was unreachable).
//
// Guard against FALSE SLEEP UNDER FORCE: a grain with a non-zero external
// (body/field) acceleration is woken and its low-energy counter is reset;
// gravity alone is not an external force (a supported grain may sleep).
//
// Wake cascades are deterministic: events ordered by (due, priority, seq),
// each grain wakes at most once, every enqueued event is processed (no loss).
#pragma once

#include "sph_perf.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace cl001 {

struct Config {
    double rho0 = 1000.0, B = 2000.0, gamma = 7.0, mu = 0.018, g = 980.0;
    double dx = 2.0, h = 4.0, mass = 0.008, radius = 2.0;
    double sleep_energy = 50.0, micro = 1.0;
    int sleep_frames = 30, cooldown_frames = 60;
    double impact_min = 100.0, restitution = 0.2;
    double dt = 1.0 / 60.0;
    int frames = 600;
    double bmin[3] = {-100.0, -100.0, 0.0};
    double bmax[3] = {100.0, 100.0, 100.0};
    int max_substeps = 64;
    bool no_tension = true;
    bool bed_shear = true;   // bViscousBed + TransferBedShear (no sleep threshold change)
    int nx = 8, ny = 8, nz = 8;
    double z0 = 2.0;
};

struct RunResult {
    int frames = 0;
    int remaining = 0;
    int sleep_count = 0;
    int first_sleep_frame = -1;
    int max_substeps = 0;
    int refused = 0;
    double peak_speed = 0.0;
    double mass0 = 0.0;
    double returned_mass = 0.0;
    double residual = 0.0;
    double volume_mass = 0.0;
    bool finite = true;
    bool leaked = false;
    std::string why;
};

class Core {
public:
    Config cfg;
    sph::Params prm;
    sph::SoA s;
    std::vector<int> low, cooldown;
    std::vector<double> ex_ax, ex_ay, ex_az;
    double volume_mass = 0.0, mass0 = 0.0, returned = 0.0, volume0 = 0.0;
    int sleep_count = 0, first_sleep = -1, max_sub = 0, refused = 0, frame = 0;
    double peak = 0.0;
    bool finite_ok = true, leaked = false;
    std::string why;
    long long wall_hits = 0, wall_sticky = 0, wall_bounces = 0;
    long long pairs_last = 0;

    void init(const Config& c) {
        cfg = c;
        prm.rho0 = c.rho0; prm.B = c.B; prm.gamma = c.gamma; prm.mu = c.mu; prm.g = c.g;
        prm.dx = c.dx; prm.h = c.h; prm.mass = c.mass; prm.radius = c.radius;
        prm.impact_min = c.impact_min; prm.restitution = c.restitution; prm.no_tension = c.no_tension;
        s.mass = c.mass;
        const int nx = c.nx, ny = c.ny, nz = c.nz;
        s.resize(nx * ny * nz);
        int k = 0;
        for (int iz = 0; iz < nz; ++iz)
            for (int iy = 0; iy < ny; ++iy)
                for (int ix = 0; ix < nx; ++ix) {
                    s.x[k] = -7.0 + c.dx * ix;
                    s.y[k] = -7.0 + c.dx * iy;
                    s.z[k] = c.z0 + c.dx * iz;
                    s.vx[k] = s.vy[k] = s.vz[k] = 0.0;
                    ++k;
                }
        const int N = s.n();
        low.assign(N, 0);
        cooldown.assign(N, 0);
        ex_ax.assign(N, 0.0); ex_ay.assign(N, 0.0); ex_az.assign(N, 0.0);
        mass0 = N * c.mass;
        volume0 = (c.bmax[0] - c.bmin[0]) * (c.bmax[1] - c.bmin[1]) * (c.bmax[2] - c.bmin[2]) * 1e-6 * c.rho0;
        volume_mass = volume0;
        returned = 0.0; sleep_count = 0; first_sleep = -1; max_sub = 0; refused = 0; frame = 0;
        peak = 0.0; finite_ok = true; leaked = false; why.clear();
        wall_hits = wall_sticky = wall_bounces = 0;
    }

    void apply_external_force(int i, double ax, double ay, double az) {
        if (i < 0 || i >= s.n()) return;
        ex_ax[i] = ax; ex_ay[i] = ay; ex_az[i] = az;
    }

    bool radius_ok_placeholder(int) const { return cfg.radius > 0.0; }

    double step_limit() const {
        double vmax = 0.0, rhomax = cfg.rho0;
        for (int i = 0; i < s.n(); ++i) {
            const double v = std::sqrt(s.vx[i] * s.vx[i] + s.vy[i] * s.vy[i] + s.vz[i] * s.vz[i]);
            vmax = std::max(vmax, v);
            rhomax = std::max(rhomax, s.rho[i]);
        }
        const double ratio = std::max(1.0, rhomax / cfg.rho0);
        const double c_si = std::sqrt(cfg.B * cfg.gamma / cfg.rho0 * std::pow(ratio, cfg.gamma - 1.0));
        const double c_cm = c_si * 100.0;
        const double acoustic = 0.4 * cfg.h / (c_cm + vmax);
        const double nu_cm2 = (cfg.mu / cfg.rho0) * 1e4;  // m^2/s -> cm^2/s
        const double visc = nu_cm2 > 0.0 ? 0.125 * cfg.h * cfg.h / nu_cm2 : 1e30;
        return std::min(acoustic, visc);
    }

    void shrink(int new_n) {
        s.x.resize(new_n); s.y.resize(new_n); s.z.resize(new_n);
        s.vx.resize(new_n); s.vy.resize(new_n); s.vz.resize(new_n);
        s.rho.resize(new_n); s.p.resize(new_n);
        low.resize(new_n); cooldown.resize(new_n);
        ex_ax.resize(new_n); ex_ay.resize(new_n); ex_az.resize(new_n);
    }
    void swap_remove(int i) {
        const int last = s.n() - 1;
        if (i != last) {
            s.x[i] = s.x[last]; s.y[i] = s.y[last]; s.z[i] = s.z[last];
            s.vx[i] = s.vx[last]; s.vy[i] = s.vy[last]; s.vz[i] = s.vz[last];
            s.rho[i] = s.rho[last]; s.p[i] = s.p[last];
            low[i] = low[last]; cooldown[i] = cooldown[last];
            ex_ax[i] = ex_ax[last]; ex_ay[i] = ex_ay[last]; ex_az[i] = ex_az[last];
        }
        shrink(last);
    }

    // Port of FCore::TransferBedShear: supported grains (vz==0 on the floor)
    // lose tangential velocity through a viscous bed film.  This is physics,
    // not a sleep-threshold change: SleepEnergyJ/MicroSpeedCmS stay untouched.
    void bed_shear(double dt) {
        if (!cfg.bed_shear || !(cfg.mu > 0.0) || !(dt > 0.0) || s.n() == 0) return;
        const double rho = cfg.rho0;
        const double pitch = 2.0 * cfg.dx;  // GrainRadiusNearCm = dx
        const double spanX = cfg.bmax[0] - cfg.bmin[0], spanY = cfg.bmax[1] - cfg.bmin[1];
        if (!(spanX > 0.0 && spanY > 0.0) || std::max(spanX, spanY) / pitch > 1e8) return;
        const int Nx = std::max(1, (int)std::ceil(spanX / pitch));
        const int Ny = std::max(1, (int)std::ceil(spanY / pitch));
        const double Dx = spanX / Nx, Dy = spanY / Ny;
        const double kgPerM = rho * Dx * Dy * 1e-4;
        const double nuDt = cfg.mu * dt / rho;
        if (!(kgPerM > 0.0 && nuDt > 0.0)) return;
        std::vector<double> depth((size_t)Nx * Ny, 0.0);
        auto visit = [&](const double px, const double py, auto&& fn) {
            const double X = std::clamp((px - cfg.bmin[0]) / Dx - 0.5, 0.0, (double)(Nx - 1));
            const double Y = std::clamp((py - cfg.bmin[1]) / Dy - 0.5, 0.0, (double)(Ny - 1));
            const int I = (int)std::floor(X), J = (int)std::floor(Y);
            const double U = X - I, V = Y - J;
            fn(I, J, (1.0 - U) * (1.0 - V));
            if (U > 0.0) fn(std::min(I + 1, Nx - 1), J, U * (1.0 - V));
            if (V > 0.0) fn(I, std::min(J + 1, Ny - 1), (1.0 - U) * V);
            if (U > 0.0 && V > 0.0) fn(std::min(I + 1, Nx - 1), std::min(J + 1, Ny - 1), U * V);
        };
        auto supported = [&](int i) {
            return s.mass > 0 && cfg.radius > 0.0 && s.vz[i] == 0.0 &&
                   s.z[i] <= cfg.bmin[2] + cfg.radius + 1e-9;
        };
        for (int i = 0; i < s.n(); ++i) {
            if (!supported(i)) continue;
            visit(s.x[i], s.y[i], [&](int I, int J, double w) { depth[(size_t)I * Ny + J] += w * cfg.mass / kgPerM; });
        }
        for (double& H : depth) {
            if (!(H > 0.0) || !std::isfinite(H)) { H = 1.0; continue; }
            H = std::exp(-3.0 * nuDt / (H * H));
        }
        for (int i = 0; i < s.n(); ++i) {
            if (!supported(i)) continue;
            if (s.vx[i] == 0.0 && s.vy[i] == 0.0) continue;
            double retained = 0.0, weight = 0.0;
            visit(s.x[i], s.y[i], [&](int I, int J, double w) {
                retained += w * depth[(size_t)I * Ny + J];
                weight += w;
            });
            if (!(weight > 0.0)) continue;
            const double factor = retained / weight;
            s.vx[i] *= factor;
            s.vy[i] *= factor;
        }
    }

    void step_sleep() {
        const int n0 = s.n();
        for (int i = n0 - 1; i >= 0; --i) {
            if (i >= s.n()) continue;
            if (cooldown[i] > 0) --cooldown[i];
            if (cooldown[i] != 0) continue;
            const double v2 = s.vx[i] * s.vx[i] + s.vy[i] * s.vy[i] + s.vz[i] * s.vz[i];
            const double speed = std::sqrt(v2);
            const double energy = 0.00005 * cfg.mass * v2 +
                                  0.0001 * cfg.mass * cfg.g * std::max(0.0, s.z[i]);
            if (energy < cfg.sleep_energy && speed < cfg.micro) {
                if (++low[i] >= cfg.sleep_frames) {
                    volume_mass += cfg.mass;
                    returned += cfg.mass;
                    ++sleep_count;
                    if (first_sleep < 0) first_sleep = frame;
                    swap_remove(i);
                }
            } else {
                low[i] = 0;
            }
        }
    }

    bool step() {
        if (s.n() == 0) { ++frame; return true; }
        double remaining = cfg.dt;
        int sub = 0;
        sph::Grid grid;
        sph::CSR csr;
        while (remaining > 0.0 && s.n() > 0) {
            const double limit = step_limit();
            if (!(limit > 0.0) || !std::isfinite(limit) || remaining / limit > 1e9) {
                ++refused; finite_ok = false; why = "bad_step_limit"; break;
            }
            int div = (int)std::ceil(remaining / limit);
            if (div < 1) div = 1;
            if (div > cfg.max_substeps) { ++refused; finite_ok = false; why = "substep_cap"; break; }
            const double dt_sub = remaining / div;
            remaining -= dt_sub;
            ++sub;
            max_sub = std::max(max_sub, sub);
            sph::build_grid(s, cfg.h, grid);
            sph::build_csr(s, grid, cfg.h, csr);
            pairs_last = csr.pairs();
            std::string e;
            if (!sph::density_pass(s, prm, csr, &e)) { finite_ok = false; why = e; break; }
            // external force guard: wake + reset low-energy counter
            for (int i = 0; i < s.n(); ++i) {
                if (ex_ax[i] != 0.0 || ex_ay[i] != 0.0 || ex_az[i] != 0.0) {
                    s.vx[i] += ex_ax[i] * dt_sub;
                    s.vy[i] += ex_ay[i] * dt_sub;
                    s.vz[i] += ex_az[i] * dt_sub;
                    low[i] = 0;
                    cooldown[i] = cfg.cooldown_frames;
                }
            }
            if (!sph::force_pass(s, prm, csr, dt_sub, nullptr, &e)) { finite_ok = false; why = e; break; }
            const auto b = sph::resolve_boundary(s, prm, cfg.bmin[0], cfg.bmax[0], cfg.bmin[1], cfg.bmax[1],
                                                 cfg.bmin[2], cfg.bmax[2], cfg.radius, cfg.restitution,
                                                 cfg.impact_min);
            wall_hits += b.hits; wall_sticky += b.sticky; wall_bounces += b.bounces;
            if (b.leaked) leaked = true;
            if (cfg.bed_shear) bed_shear(dt_sub);
            for (int i = 0; i < s.n(); ++i) {
                const double v = std::sqrt(s.vx[i] * s.vx[i] + s.vy[i] * s.vy[i] + s.vz[i] * s.vz[i]);
                peak = std::max(peak, v);
            }
        }
        step_sleep();
        ++frame;
        return finite_ok;
    }

    RunResult result() const {
        RunResult r;
        r.frames = frame;
        r.remaining = s.n();
        r.sleep_count = sleep_count;
        r.first_sleep_frame = first_sleep;
        r.max_substeps = max_sub;
        r.refused = refused;
        r.peak_speed = peak;
        r.mass0 = mass0;
        r.returned_mass = returned;
        r.volume_mass = volume_mass;
        r.residual = (volume_mass + (double)s.n() * cfg.mass) - (volume0 + mass0);
        r.finite = finite_ok;
        r.leaked = leaked;
        r.why = why;
        return r;
    }

    // Per-particle diagnostic for the CL-001 remainder (speed, energy, low, cooldown, pos).
    struct Diag { int n; double max_speed; double max_energy; double min_z; double max_z; int low_ge_1; int cooldown_gt_0; };
    Diag diag() const {
        Diag d{};
        d.n = s.n();
        d.min_z = 1e300; d.max_z = -1e300;
        for (int i = 0; i < s.n(); ++i) {
            const double v2 = s.vx[i] * s.vx[i] + s.vy[i] * s.vy[i] + s.vz[i] * s.vz[i];
            const double speed = std::sqrt(v2);
            const double energy = 0.00005 * cfg.mass * v2 + 0.0001 * cfg.mass * cfg.g * std::max(0.0, s.z[i]);
            d.max_speed = std::max(d.max_speed, speed);
            d.max_energy = std::max(d.max_energy, energy);
            d.min_z = std::min(d.min_z, s.z[i]);
            d.max_z = std::max(d.max_z, s.z[i]);
            if (low[i] >= 1) ++d.low_ge_1;
            if (cooldown[i] > 0) ++d.cooldown_gt_0;
        }
        return d;
    }
};

inline RunResult run_cl001(const Config& c = Config()) {
    Core core;
    core.init(c);
    for (int f = 0; f < c.frames; ++f) core.step();
    return core.result();
}

// Wall regression: one grain dropped from 30 cm above the floor.
//   fixed=false -> old always-bounce rule (impact_min=0): never sleeps
//   fixed=true  -> WATER-2-FIX rule (impact_min=100): sticky contact -> sleeps
inline RunResult run_wall_regression(bool fixed, int frames = 400) {
    Config c;
    c.nx = c.ny = c.nz = 1;
    c.z0 = 30.0;
    c.impact_min = fixed ? 100.0 : 0.0;
    c.frames = frames;
    Core core;
    core.init(c);
    for (int f = 0; f < frames; ++f) core.step();
    return core.result();
}

// Wall fixed-point regression at the full frame dt (1/60 s, no substeps):
// the old always-bounce rule (impact_min=0) has the reflection fixed point
// e*g*dt/(1+e) = 0.2*980*(1/60)/1.2 = 2.72 cm/s > MicroSpeedCmS=1, so the
// grain never sleeps.  The WATER-2-FIX rule (impact_min=100) makes a
// low-speed floor contact sticky (e=0): v=0 -> 30 low-energy frames -> sleep.
struct WallFixedPoint {
    int frames = 0, sleep_count = 0, remaining = 0, first_sleep = -1;
    double final_speed = 0.0, steady_speed = 0.0;
    double residual = 0.0;
};
inline WallFixedPoint run_wall_fixed_point(bool fixed, int frames = 400) {
    Config c;
    WallFixedPoint r;
    r.frames = frames;
    const double dt = 1.0 / 60.0, g = 980.0, R = 2.0, e = 0.2, micro = 1.0;
    const double impact_min = fixed ? 100.0 : 0.0;
    double z = R, vz = 0.0;
    int low = 0, cooldown = 0, sleep_count = 0;
    double volume = 4000.0, mass = 0.008;
    for (int f = 0; f < frames; ++f) {
        vz -= g * dt;
        z += vz * dt;
        if (z < R) {
            z = R;
            if (vz < 0.0) {
                const double in = -vz;
                vz = (in >= impact_min) ? in * e : 0.0;
            }
        }
        if (cooldown > 0) --cooldown;
        if (cooldown == 0) {
            const double speed = std::fabs(vz);
            const double energy = 0.00005 * mass * vz * vz + 0.0001 * mass * g * std::max(0.0, z);
            if (energy < 50.0 && speed < micro) {
                if (++low >= 30) {
                    ++sleep_count;
                    volume += mass;
                    if (r.first_sleep < 0) r.first_sleep = f;
                    r.remaining = 0;
                    r.final_speed = 0.0;
                    r.residual = volume - (4000.0 + mass);
                    break;
                }
            } else {
                low = 0;
            }
        }
        r.remaining = 1;
        r.final_speed = std::fabs(vz);
        if (f > frames / 2) r.steady_speed = std::fabs(vz);
    }
    r.sleep_count = sleep_count;
    return r;
}

// Deep basin: depth 300 cm, the same 512-grain lattice starts at z=250 cm.
inline RunResult run_deep_basin(int frames = 600) {
    Config c;
    c.bmax[2] = 300.0;
    c.z0 = 250.0;
    c.frames = frames;
    return run_cl001(c);
}

// False sleep under force: a single supported grain; optional constant
// external acceleration applied every frame.  Without force it sleeps;
// with force it must not sleep (wake + low-energy reset).
inline RunResult run_force_sleep(bool with_force, int frames = 400) {
    Config c;
    c.nx = c.ny = c.nz = 1;
    c.z0 = 2.0;  // already resting on the floor (z = radius)
    c.frames = frames;
    Core core;
    core.init(c);
    for (int f = 0; f < frames; ++f) {
        if (with_force) core.apply_external_force(0, 0.0, 0.0, 50.0);  // 50 cm/s^2 upward
        core.step();
    }
    return core.result();
}

// ---------------------------------------------------------------------
// Deterministic wake cascade (no lost events)
// ---------------------------------------------------------------------
struct WakeEvent {
    long long due = 0;
    int priority = 0;
    long long seq = 0;
    int source = -1;
    int target = -1;
};
inline bool wake_order(const WakeEvent& a, const WakeEvent& b) {
    if (a.due != b.due) return a.due < b.due;
    if (a.priority != b.priority) return a.priority < b.priority;
    return a.seq < b.seq;
}

struct CascadeResult {
    int grains = 0;
    int woken = 0;
    long long events_enqueued = 0;
    long long events_processed = 0;
    long long events_lost = 0;
    uint64_t hash = 1469598103934665603ULL;
    bool deterministic = false;
    std::vector<int> wake_order_ids;
};

// Each wake event wakes every sleeping grain within radius of the source;
// each newly woken grain schedules one event at due+1 (priority 1) to wake
// its own neighbourhood.  Events are processed in (due, priority, seq) order.
inline CascadeResult run_wake_cascade(int nx = 8, int ny = 8, int nz = 8, int sources = 50, int ticks = 12,
                                      double radius = 5.0) {
    CascadeResult r;
    const int N = nx * ny * nz;
    r.grains = N;
    std::vector<double> x(N), y(N), z(N);
    int k = 0;
    for (int iz = 0; iz < nz; ++iz)
        for (int iy = 0; iy < ny; ++iy)
            for (int ix = 0; ix < nx; ++ix) {
                x[k] = -7.0 + 2.0 * ix; y[k] = -7.0 + 2.0 * iy; z[k] = 2.0 + 2.0 * iz;
                ++k;
            }
    std::vector<uint8_t> asleep(N, 1);
    std::vector<WakeEvent> events;
    std::vector<WakeEvent> log;
    long long seq = 0;
    auto enqueue = [&](long long due, int prio, int src, int tgt) {
        events.push_back(WakeEvent{due, prio, seq++, src, tgt});
        ++r.events_enqueued;
    };
    // fixed initial sources from an LCG seed 12345
    uint64_t s = 12345;
    auto next = [&]() { s = s * 6364136223846793005ULL + 1442695040888963407ULL; return s >> 33; };
    for (int i = 0; i < sources; ++i) {
        const int src = (int)(next() % (uint64_t)N);
        enqueue(1 + (i % ticks), 0, -1, src);
    }
    for (int t = 0; t <= ticks; ++t) {
        // process all events due == t, sorted by (due, priority, seq)
        std::vector<WakeEvent> due;
        std::vector<WakeEvent> rest;
        for (const auto& e : events) (e.due <= t ? due : rest).push_back(e);
        events.swap(rest);
        std::sort(due.begin(), due.end(), wake_order);
        for (const auto& e : due) {
            ++r.events_processed;
            log.push_back(e);
            const int tgt = e.target;
            if (tgt < 0 || tgt >= N || !asleep[tgt]) continue;
            // wake every sleeping grain in the radius around tgt (deterministic id order)
            std::vector<int> hit;
            for (int j = 0; j < N; ++j) {
                if (!asleep[j]) continue;
                const double dx = x[j] - x[tgt], dy = y[j] - y[tgt], dz = z[j] - z[tgt];
                if (dx * dx + dy * dy + dz * dz <= radius * radius) hit.push_back(j);
            }
            for (int j : hit) {
                asleep[j] = 0;
                ++r.woken;
                r.wake_order_ids.push_back(j);
                if (t + 1 <= ticks) enqueue(t + 1, 1, tgt, j);
            }
        }
    }
    r.events_lost = r.events_enqueued - r.events_processed;
    for (int id : r.wake_order_ids) {
        r.hash ^= (uint64_t)(id + 1);
        r.hash *= 1099511628211ULL;
    }
    // determinism is decided by the caller running twice; here we report
    // structural invariants: no event lost, every woken grain unique.
    std::vector<int> uniq = r.wake_order_ids;
    std::sort(uniq.begin(), uniq.end());
    uniq.erase(std::unique(uniq.begin(), uniq.end()), uniq.end());
    r.deterministic = (r.events_lost == 0) && ((int)uniq.size() == r.woken) && (r.woken <= N);
    return r;
}

}  // namespace cl001
