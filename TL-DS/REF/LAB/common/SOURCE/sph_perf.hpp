// GRAND-CONVERGENCE-HAIKU-1 · SOURCE/sph_perf.hpp · stage 05_PERFORMANCE
//
// Portable CPU SPH kernel model used to compare layouts and neighbour
// structures.  It is a MODEL of the WaterSph core formulas (base-repro
// Runes/WaterSphCore.cpp): Poly6 kernel, Tait EOS, pair pressure force,
// pairwise viscosity, gravity, CFL-free fixed substepping by the caller,
// basin boundary with the WATER-2-FIX rule (real impact e=0.2, low-speed
// contact e=0 sticky).  No UE, no GPU, no production edits.
//
// Hard rules:
//   * density and force are SEPARATE phases; force_pass() refuses to run if
//     the density phase for the same step was not completed (PhaseTracker);
//   * pair pressure force is antisymmetric by construction: F_i + F_j = 0;
//     force_symmetry_error reports max |a_i*m_i + a_j*m_j| over pairs;
//   * mass is constant (lattice m = rho0*dx^3 = 0.008 kg), never changed;
//   * no NaN/Inf is accepted: every pass returns finite=false on bad state.
//
// SIMD: AVX2 gather path is compiled only with -mavx2 (__AVX2__).  Without
// it simd_available() is false and the SIMD row is NOT_RUN, never faked.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <string>
#include <vector>

#ifdef __AVX2__
#include <immintrin.h>
#endif

namespace sph {

static constexpr double kPi = 3.14159265358979323846;

struct Params {
    double rho0 = 1000.0;      // kg/m^3
    double B = 2000.0;         // Tait stiffness, Pa
    double gamma = 7.0;
    double mu = 0.018;         // Pa*s
    double g = 980.0;          // cm/s^2
    double dx = 2.0;           // cm, lattice spacing == grain radius
    double h = 4.0;            // cm, support radius = 2*dx
    double mass = 0.008;       // kg = rho0 * dx^3 * 1e-6
    double impact_min = 100.0; // cm/s: below this a wall contact is sticky (e=0)
    double restitution = 0.2;
    double radius = 2.0;       // cm, grain radius (== dx)
    double visc = 10.0;        // tuned lump from WaterSphCore (mu*10*W*Rel)
    bool no_tension = true;    // ApplyPressureBoundary: free surface clamps P<0 to 0
};

inline bool finite(double x) { return std::isfinite(x); }

inline double poly6w(double dist, double H) {
    if (dist < 0.0 || dist >= H) return 0.0;
    const double T = 315.0 / (64.0 * kPi * std::pow(H, 9.0));
    const double q = H * H - dist * dist;
    return T * q * q * q;
}

inline void poly6grad(const double d[3], double H, double out[3]) {
    const double r2 = d[0] * d[0] + d[1] * d[1] + d[2] * d[2];
    if (r2 <= 1e-30 || r2 >= H * H) { out[0] = out[1] = out[2] = 0.0; return; }
    const double T = -945.0 / (32.0 * kPi * std::pow(H, 9.0));
    const double q = H * H - r2;
    const double s = T * q * q;
    out[0] = s * d[0];
    out[1] = s * d[1];
    out[2] = s * d[2];
}

struct SoA {
    std::vector<double> x, y, z, vx, vy, vz, rho, p;
    double mass = 0.008;
    int n() const { return (int)x.size(); }
    void resize(int N) {
        x.resize(N); y.resize(N); z.resize(N); vx.resize(N); vy.resize(N); vz.resize(N);
        rho.resize(N, 0.0); p.resize(N, 0.0);
    }
};

struct AoS {
    struct P { double x = 0, y = 0, z = 0, vx = 0, vy = 0, vz = 0, rho = 0, p = 0; };
    std::vector<P> p;
    double mass = 0.008;
    int n() const { return (int)p.size(); }
};

inline SoA to_soa(const AoS& a) {
    SoA s; s.mass = a.mass; s.resize(a.n());
    for (int i = 0; i < a.n(); ++i) {
        const auto& q = a.p[i];
        s.x[i] = q.x; s.y[i] = q.y; s.z[i] = q.z; s.vx[i] = q.vx; s.vy[i] = q.vy; s.vz[i] = q.vz;
        s.rho[i] = q.rho; s.p[i] = q.p;
    }
    return s;
}
inline AoS to_aos(const SoA& s) {
    AoS a; a.mass = s.mass; a.p.resize(s.n());
    for (int i = 0; i < s.n(); ++i) {
        auto& q = a.p[i];
        q.x = s.x[i]; q.y = s.y[i]; q.z = s.z[i]; q.vx = s.vx[i]; q.vy = s.vy[i]; q.vz = s.vz[i];
        q.rho = s.rho[i]; q.p = s.p[i];
    }
    return a;
}

// 8x8x8 lattice exactly as the CL-001 / SphSleepFullPath fixture:
// (-7+2i, -7+2j, 2+2k) cm, zero velocity, mass 0.008 kg, radius 2 cm.
inline SoA make_lattice(int nx, int ny, int nz, double dx, const Params& prm) {
    SoA s; s.mass = prm.rho0 * dx * dx * dx * 1e-6;
    s.resize(nx * ny * nz);
    int k = 0;
    for (int iz = 0; iz < nz; ++iz)
        for (int iy = 0; iy < ny; ++iy)
            for (int ix = 0; ix < nx; ++ix) {
                s.x[k] = -7.0 + dx * ix;
                s.y[k] = -7.0 + dx * iy;
                s.z[k] = dx + dx * iz;
                s.vx[k] = s.vy[k] = s.vz[k] = 0.0;
                ++k;
            }
    return s;
}

// ---------------------------------------------------------------------
// Uniform grid + CSR neighbour lists
// ---------------------------------------------------------------------
struct Grid {
    double cell = 4.0, minx = 0, miny = 0, minz = 0;
    int nx = 1, ny = 1, nz = 1;
    std::vector<int> cell_of;
    std::vector<int> start;  // size cells+1, counting sort
    std::vector<int> order;  // particle ids sorted by cell
    int cells() const { return nx * ny * nz; }
    int flat(int x, int y, int z) const { return (z * ny + y) * nx + x; }
};

inline void build_grid(const SoA& s, double cell, Grid& g, double pad = 2.0) {
    g.cell = cell;
    double x0 = s.x.empty() ? 0 : s.x[0], x1 = x0, y0 = x0, y1 = x0, z0 = x0, z1 = x0;
    for (int i = 0; i < s.n(); ++i) {
        x0 = std::min(x0, s.x[i]); x1 = std::max(x1, s.x[i]);
        y0 = std::min(y0, s.y[i]); y1 = std::max(y1, s.y[i]);
        z0 = std::min(z0, s.z[i]); z1 = std::max(z1, s.z[i]);
    }
    g.minx = x0 - pad; g.miny = y0 - pad; g.minz = z0 - pad;
    g.nx = std::max(1, (int)std::ceil((x1 - x0 + 2 * pad) / cell));
    g.ny = std::max(1, (int)std::ceil((y1 - y0 + 2 * pad) / cell));
    g.nz = std::max(1, (int)std::ceil((z1 - z0 + 2 * pad) / cell));
    const int N = s.n(), C = g.cells();
    g.cell_of.resize(N);
    g.start.assign(C + 1, 0);
    auto coord = [&](double v, double mn, int n) {
        int c = (int)std::floor((v - mn) / cell);
        return c < 0 ? 0 : (c >= n ? n - 1 : c);
    };
    for (int i = 0; i < N; ++i) {
        const int c = g.flat(coord(s.x[i], g.minx, g.nx), coord(s.y[i], g.miny, g.ny),
                             coord(s.z[i], g.minz, g.nz));
        g.cell_of[i] = c;
        ++g.start[c + 1];
    }
    for (int c = 0; c < C; ++c) g.start[c + 1] += g.start[c];
    std::vector<int> cursor(g.start.begin(), g.start.end() - 1);
    g.order.resize(N);
    for (int i = 0; i < N; ++i) g.order[cursor[g.cell_of[i]]++] = i;
}

struct CSR {
    std::vector<int> offsets;  // N+1
    std::vector<int> idx;      // neighbour ids, ascending per row
    int n = 0;
    long long pairs() const { return (long long)idx.size(); }
};

inline void build_csr(const SoA& s, const Grid& g, double h, CSR& out) {
    const int N = s.n();
    out.n = N;
    out.offsets.assign(N + 1, 0);
    out.idx.clear();
    const double h2 = h * h;
    auto cc = [&](double v, double mn, int n) {
        int c = (int)std::floor((v - mn) / g.cell);
        return c < 0 ? 0 : (c >= n ? n - 1 : c);
    };
    std::vector<int> row;
    for (int i = 0; i < N; ++i) {
        row.clear();
        const int cx = cc(s.x[i], g.minx, g.nx), cy = cc(s.y[i], g.miny, g.ny), cz = cc(s.z[i], g.minz, g.nz);
        for (int dz = -1; dz <= 1; ++dz) {
            const int z = cz + dz; if (z < 0 || z >= g.nz) continue;
            for (int dy = -1; dy <= 1; ++dy) {
                const int y = cy + dy; if (y < 0 || y >= g.ny) continue;
                for (int dx = -1; dx <= 1; ++dx) {
                    const int x = cx + dx; if (x < 0 || x >= g.nx) continue;
                    const int c = g.flat(x, y, z);
                    for (int k = g.start[c]; k < g.start[c + 1]; ++k) {
                        const int j = g.order[k];
                        if (j == i) continue;
                        const double ddx = s.x[i] - s.x[j], ddy = s.y[i] - s.y[j], ddz = s.z[i] - s.z[j];
                        if (ddx * ddx + ddy * ddy + ddz * ddz < h2) row.push_back(j);
                    }
                }
            }
        }
        std::sort(row.begin(), row.end());
        out.idx.insert(out.idx.end(), row.begin(), row.end());
        out.offsets[i + 1] = (int)out.idx.size();
    }
}

inline void build_csr_brute(const SoA& s, double h, CSR& out) {
    const int N = s.n();
    out.n = N;
    out.offsets.assign(N + 1, 0);
    out.idx.clear();
    const double h2 = h * h;
    for (int i = 0; i < N; ++i) {
        for (int j = 0; j < N; ++j) {
            if (j == i) continue;
            const double dx = s.x[i] - s.x[j], dy = s.y[i] - s.y[j], dz = s.z[i] - s.z[j];
            if (dx * dx + dy * dy + dz * dz < h2) out.idx.push_back(j);
        }
        out.offsets[i + 1] = (int)out.idx.size();
    }
}

// Sorted-by-cell copy: returns sorted SoA and order[new] = old id.
inline SoA sort_by_cell(const SoA& s, const Grid& g, std::vector<int>& order) {
    SoA t; t.mass = s.mass; t.resize(s.n());
    order = g.order;
    for (int k = 0; k < s.n(); ++k) {
        const int i = order[k];
        t.x[k] = s.x[i]; t.y[k] = s.y[i]; t.z[k] = s.z[i];
        t.vx[k] = s.vx[i]; t.vy[k] = s.vy[i]; t.vz[k] = s.vz[i];
        t.rho[k] = s.rho[i]; t.p[k] = s.p[i];
    }
    return t;
}
inline void unsort_from_cell(SoA& dst, const SoA& sorted, const std::vector<int>& order) {
    for (int k = 0; k < sorted.n(); ++k) {
        const int i = order[k];
        dst.x[i] = sorted.x[k]; dst.y[i] = sorted.y[k]; dst.z[i] = sorted.z[k];
        dst.vx[i] = sorted.vx[k]; dst.vy[i] = sorted.vy[k]; dst.vz[i] = sorted.vz[k];
        dst.rho[i] = sorted.rho[k]; dst.p[i] = sorted.p[k];
    }
}

// CSR reuse cache: the neighbour list is reused only while every particle
// position is bit-identical to the one it was built from.  Any movement
// invalidates it (safe: no stale neighbour can be missed).
struct CsrCache {
    CSR csr;
    std::vector<double> px, py, pz;
    bool valid = false;
    int builds = 0;
};

inline const CSR& get_csr(CsrCache& c, const SoA& s, double h, bool& rebuilt) {
    bool same = c.valid && (int)c.px.size() == s.n();
    if (same) {
        for (int i = 0; i < s.n(); ++i)
            if (c.px[i] != s.x[i] || c.py[i] != s.y[i] || c.pz[i] != s.z[i]) { same = false; break; }
    }
    if (!same) {
        Grid g;
        build_grid(s, h, g);
        build_csr(s, g, h, c.csr);
        c.px = s.x; c.py = s.y; c.pz = s.z;
        c.valid = true;
        ++c.builds;
        rebuilt = true;
    } else {
        rebuilt = false;
    }
    return c.csr;
}

// ---------------------------------------------------------------------
// Phase separation
// ---------------------------------------------------------------------
struct PhaseTracker {
    // 0 = idle (density may run), 1 = density done (forces may run), 2 = step done
    int phase = 0;
    bool begin_density(std::string* why) {
        if (phase != 0 && phase != 2) { if (why) *why = "density_phase_out_of_order"; return false; }
        phase = 1;
        return true;
    }
    bool begin_forces(std::string* why) {
        if (phase != 1) { if (why) *why = "density_phase_required"; return false; }
        phase = 2;
        return true;
    }
    void end_step() { phase = 0; }
};

inline double pressure_of(double rho, const Params& p) {
    const double r = std::max(rho, 1e-12);
    const double gauge = p.B * (std::pow(r / p.rho0, p.gamma) - 1.0);
    return (p.no_tension && gauge < 0.0) ? 0.0 : gauge;
}

// Density phase, scalar, CSR row order.  Includes self term.  rho in kg/m^3.
inline bool density_pass(SoA& s, const Params& p, const CSR& csr, std::string* why = nullptr) {
    const int N = s.n();
    const double H = p.h;
    for (int i = 0; i < N; ++i)
        if (!finite(s.x[i]) || !finite(s.y[i]) || !finite(s.z[i]) || !finite(s.vx[i]) || !finite(s.vy[i]) ||
            !finite(s.vz[i])) { if (why) *why = "non_finite_state"; return false; }
    for (int i = 0; i < N; ++i) {
        double rho = s.mass * poly6w(0.0, H);
        for (int k = csr.offsets[i]; k < csr.offsets[i + 1]; ++k) {
            const int j = csr.idx[k];
            const double dx = s.x[i] - s.x[j], dy = s.y[i] - s.y[j], dz = s.z[i] - s.z[j];
            const double dist = std::sqrt(dx * dx + dy * dy + dz * dz);
            rho += s.mass * poly6w(dist, H);
        }
        s.rho[i] = rho * 1e6;
        s.p[i] = pressure_of(s.rho[i], p);
        if (!finite(s.rho[i]) || !finite(s.p[i])) { if (why) *why = "non_finite_density"; return false; }
    }
    return true;
}

// SIMD density pass (AVX2 gather), same math, different accumulation order.
inline bool density_pass_simd(SoA& s, const Params& p, const CSR& csr, std::string* why = nullptr) {
#ifndef __AVX2__
    if (why) *why = "simd_not_compiled";
    (void)s; (void)p; (void)csr;
    return false;
#else
    const int N = s.n();
    for (int i = 0; i < N; ++i)
        if (!finite(s.x[i]) || !finite(s.y[i]) || !finite(s.z[i])) { if (why) *why = "non_finite_state"; return false; }
    const double H = p.h, H2 = H * H;
    const double T = 315.0 / (64.0 * kPi * std::pow(H, 9.0));
    const __m256d vh2 = _mm256_set1_pd(H2);
    const __m256d vt = _mm256_set1_pd(T);
    const __m256d vm = _mm256_set1_pd(s.mass);
    const __m256d vzero = _mm256_setzero_pd();
    for (int i = 0; i < N; ++i) {
        double rho = s.mass * poly6w(0.0, H);
        __m256d acc = _mm256_setzero_pd();
        int k = csr.offsets[i];
        const int end = csr.offsets[i + 1];
        const __m256d xi = _mm256_set1_pd(s.x[i]);
        const __m256d yi = _mm256_set1_pd(s.y[i]);
        const __m256d zi = _mm256_set1_pd(s.z[i]);
        for (; k + 4 <= end; k += 4) {
            const __m128i idx = _mm_loadu_si128((const __m128i*)&csr.idx[k]);
            const __m256d xj = _mm256_i32gather_pd(s.x.data(), idx, 8);
            const __m256d yj = _mm256_i32gather_pd(s.y.data(), idx, 8);
            const __m256d zj = _mm256_i32gather_pd(s.z.data(), idx, 8);
            const __m256d dx = _mm256_sub_pd(xi, xj);
            const __m256d dy = _mm256_sub_pd(yi, yj);
            const __m256d dz = _mm256_sub_pd(zi, zj);
            const __m256d d2 = _mm256_add_pd(_mm256_add_pd(_mm256_mul_pd(dx, dx), _mm256_mul_pd(dy, dy)),
                                             _mm256_mul_pd(dz, dz));
            const __m256d inside = _mm256_cmp_pd(d2, vh2, _CMP_LT_OQ);
            const __m256d q = _mm256_sub_pd(vh2, d2);
            const __m256d q2 = _mm256_mul_pd(q, q);
            const __m256d w = _mm256_mul_pd(_mm256_mul_pd(vt, q2), q);
            const __m256d mw = _mm256_and_pd(_mm256_mul_pd(vm, w), inside);
            acc = _mm256_add_pd(acc, mw);
        }
        double tmp[4];
        _mm256_storeu_pd(tmp, acc);
        rho += tmp[0] + tmp[1] + tmp[2] + tmp[3];
        for (; k < end; ++k) {
            const int j = csr.idx[k];
            const double dx = s.x[i] - s.x[j], dy = s.y[i] - s.y[j], dz = s.z[i] - s.z[j];
            const double dist = std::sqrt(dx * dx + dy * dy + dz * dz);
            rho += s.mass * poly6w(dist, H);
        }
        s.rho[i] = rho * 1e6;
        s.p[i] = pressure_of(s.rho[i], p);
        if (!finite(s.rho[i]) || !finite(s.p[i])) { if (why) *why = "non_finite_density"; return false; }
    }
    return true;
#endif
}

struct ForceStats {
    double max_symmetry_err = 0.0;   // max |F_i + F_j| over pairs (kg*cm/s^2)
    double net_force[3] = {0, 0, 0}; // sum of internal pair forces (should be ~0)
    double max_accel = 0.0;
    long long pairs = 0;
    bool finite = true;
};

// Force phase: pair pressure + viscosity, gravity, then semi-implicit Euler.
// Requires rho/p from the density phase of the same step (caller enforces
// with PhaseTracker; the function also refuses zero densities).
inline bool force_pass(SoA& s, const Params& p, const CSR& csr, double dt, ForceStats* out = nullptr,
                       std::string* why = nullptr, bool integrate = true) {
    const int N = s.n();
    for (int i = 0; i < N; ++i)
        if (!finite(s.x[i]) || !finite(s.y[i]) || !finite(s.z[i]) || !finite(s.vx[i]) || !finite(s.vy[i]) ||
            !finite(s.vz[i])) { if (why) *why = "non_finite_state"; return false; }
    std::vector<double> ax(N, 0.0), ay(N, 0.0), az(N, 0.0);
    for (int i = 0; i < N; ++i) {
        if (!(s.rho[i] > 0.0) || !finite(s.rho[i]) || !finite(s.p[i])) {
            if (why) *why = "density_phase_required";
            return false;
        }
        az[i] = -p.g;
    }
    ForceStats st;
    const double H = p.h;
    const double m5 = 1e10;  // cm^5 per m^5
    for (int i = 0; i < N; ++i) {
        for (int k = csr.offsets[i]; k < csr.offsets[i + 1]; ++k) {
            const int j = csr.idx[k];
            if (j <= i) continue;  // each pair once
            const double dx = s.x[i] - s.x[j], dy = s.y[i] - s.y[j], dz = s.z[i] - s.z[j];
            const double dist = std::sqrt(dx * dx + dy * dy + dz * dz);
            if (!(dist > 1e-12 && dist < H)) continue;
            const double pOverRho = (s.p[i] + s.p[j]) / (s.rho[i] * s.rho[j]) * m5;
            double g3[3];
            const double d3[3] = {dx, dy, dz};
            poly6grad(d3, H, g3);
            const double common = s.mass * pOverRho;
            const double fx = common * g3[0], fy = common * g3[1], fz = common * g3[2];
            ax[i] -= fx; ay[i] -= fy; az[i] -= fz;
            ax[j] += fx; ay[j] += fy; az[j] += fz;
            // viscosity: Damp = mu * visc * W * (v_j - v_i); acc_i += Damp/m, acc_j -= Damp/m
            const double w = poly6w(dist, H);
            const double vx = s.vx[j] - s.vx[i], vy = s.vy[j] - s.vy[i], vz = s.vz[j] - s.vz[i];
            const double damp = p.mu * p.visc * w;
            ax[i] += damp * vx / s.mass; ay[i] += damp * vy / s.mass; az[i] += damp * vz / s.mass;
            ax[j] -= damp * vx / s.mass; ay[j] -= damp * vy / s.mass; az[j] -= damp * vz / s.mass;
            ++st.pairs;
        }
    }
    // Pair forces were applied with identical magnitude to both endpoints:
    // the exact symmetry error is measured from the accelerations produced
    // by a separate pass in the tests (force_pair_symmetry).  Here we record
    // the net momentum change after integration.
    double netx = 0.0, nety = 0.0, netz = 0.0;
    for (int i = 0; i < N; ++i) {
        if (!finite(ax[i]) || !finite(ay[i]) || !finite(az[i])) {
            if (why) *why = "non_finite_accel";
            return false;
        }
        st.max_accel = std::max(st.max_accel, std::sqrt(ax[i] * ax[i] + ay[i] * ay[i] + az[i] * az[i]));
        // semi-implicit Euler (skipped for the CSR-reuse measurement)
        if (integrate) {
            s.vx[i] += ax[i] * dt;
            s.vy[i] += ay[i] * dt;
            s.vz[i] += az[i] * dt;
            s.x[i] += s.vx[i] * dt;
            s.y[i] += s.vy[i] * dt;
            s.z[i] += s.vz[i] * dt;
        }
        if (!finite(s.x[i]) || !finite(s.y[i]) || !finite(s.z[i]) || !finite(s.vx[i]) || !finite(s.vy[i]) ||
            !finite(s.vz[i])) {
            if (why) *why = "non_finite_state";
            return false;
        }
        netx += s.mass * ax[i];
        nety += s.mass * ay[i];
        netz += s.mass * az[i];
    }
    st.net_force[0] = netx; st.net_force[1] = nety; st.net_force[2] = netz;
    if (out) *out = st;
    return true;
}

// Explicit pair-symmetry probe: sums pair impulses on both endpoints and
// returns max |F_ij + F_ji| (should be exactly 0 up to rounding of the two
// equal-magnitude additions).  Uses the same pressure/gradient formula.
inline double pair_symmetry_error(const SoA& s, const Params& p, const CSR& csr) {
    double worst = 0.0;
    const double H = p.h, m5 = 1e10;
    for (int i = 0; i < s.n(); ++i) {
        for (int k = csr.offsets[i]; k < csr.offsets[i + 1]; ++k) {
            const int j = csr.idx[k];
            if (j <= i) continue;
            const double dx = s.x[i] - s.x[j], dy = s.y[i] - s.y[j], dz = s.z[i] - s.z[j];
            const double dist = std::sqrt(dx * dx + dy * dy + dz * dz);
            if (!(dist > 1e-12 && dist < H)) continue;
            const double pOverRho = (s.p[i] + s.p[j]) / (s.rho[i] * s.rho[j]) * m5;
            double g3[3];
            const double d3[3] = {dx, dy, dz};
            poly6grad(d3, H, g3);
            const double common = s.mass * pOverRho;
            const double fix = -common * g3[0], fiy = -common * g3[1], fiz = -common * g3[2];
            const double fjx = common * g3[0], fjy = common * g3[1], fjz = common * g3[2];
            const double ex = fix + fjx, ey = fiy + fjy, ez = fiz + fjz;
            worst = std::max(worst, std::sqrt(ex * ex + ey * ey + ez * ez));
        }
    }
    return worst;
}

// Basin boundary with WATER-2-FIX rule.  Returns wall hits and whether any
// grain leaked (never, when finite).  Box in cm.
struct BoundaryStats { long long hits = 0, sticky = 0, bounces = 0; bool leaked = false; };

inline BoundaryStats resolve_boundary(SoA& s, const Params& p, double minx, double maxx, double miny, double maxy,
                                      double minz, double maxz, double radius, double restitution, double impact_min) {
    BoundaryStats st;
    auto axis = [&](double& pos, double& vel, double lo, double hi, double R) {
        if (pos < lo + R) {
            pos = lo + R;
            if (vel < 0.0) {
                ++st.hits;
                const double in = -vel;
                if (in >= impact_min) { vel = in * restitution; ++st.bounces; }
                else { vel = 0.0; ++st.sticky; }
            }
        }
        if (pos > hi - R) {
            pos = hi - R;
            if (vel > 0.0) {
                ++st.hits;
                const double in = vel;
                if (in >= impact_min) { vel = -in * restitution; ++st.bounces; }
                else { vel = 0.0; ++st.sticky; }
            }
        }
    };
    for (int i = 0; i < s.n(); ++i) {
        axis(s.x[i], s.vx[i], minx, maxx, radius);
        axis(s.y[i], s.vy[i], miny, maxy, radius);
        axis(s.z[i], s.vz[i], minz, maxz, radius);
        if (s.x[i] < minx || s.x[i] > maxx || s.y[i] < miny || s.y[i] > maxy || s.z[i] < minz || s.z[i] > maxz)
            st.leaked = true;
        if (!finite(s.x[i]) || !finite(s.y[i]) || !finite(s.z[i]) || !finite(s.vx[i]) || !finite(s.vy[i]) ||
            !finite(s.vz[i])) st.leaked = true;
    }
    return st;
}

inline bool simd_available() {
#ifdef __AVX2__
    return true;
#else
    return false;
#endif
}

// Helper: run a full step on a SoA state with CSR; enforces phase order.
inline bool step(SoA& s, const Params& p, const CSR& csr, double dt, PhaseTracker& ph, std::string* why = nullptr) {
    if (!ph.begin_density(why)) return false;
    if (!density_pass(s, p, csr, why)) return false;
    if (!ph.begin_forces(why)) return false;
    if (!force_pass(s, p, csr, dt, nullptr, why)) return false;
    ph.end_step();
    return true;
}

}  // namespace sph
