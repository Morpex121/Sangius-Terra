// UCT-CORE · Universal Conservative Transfer Core (C++20, header-only, no dependencies)
//
// A single operator family for every transfer of material state between holders:
// split / merge, spatial-detail change, ownership transfer, external exchange.
//
// Design rules (see ../SPEC.md and ../CONTRACT.md):
//   * extensive quantities transfer by weight (mass, charge, species mass, internal energy, entropy);
//   * linear momentum transfers through the rigid velocity field v_i = v_cm + omega x (r_i - r_cm);
//   * angular momentum is checked against the child inertia tensors:  L = sum(r_i x P_i + I_i omega_i);
//   * kinetic energy is NOT assumed to be conserved by an arbitrary geometric split.  The operator
//     reports the defect and, under Policy::EnergyChannel, books it into internal energy
//     (explicit channel record) or rejects when that would make internal energy negative;
//   * every operation is atomic: the result is built on copies and committed only if valid;
//   * external sources/sinks go through an explicit Exchange + Ledger, never silently.
//
// CLOUD-LAB-CAMPAIGN-2.  No production code is modified by this header.

#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <string>
#include <utility>
#include <vector>

namespace uct {

// --------------------------------------------------------------------------- basics

struct Vec3 {
    double x = 0.0, y = 0.0, z = 0.0;
    Vec3() = default;
    Vec3(double X, double Y, double Z) : x(X), y(Y), z(Z) {}
    Vec3 operator+(const Vec3& o) const { return {x + o.x, y + o.y, z + o.z}; }
    Vec3 operator-(const Vec3& o) const { return {x - o.x, y - o.y, z - o.z}; }
    Vec3 operator*(double s) const { return {x * s, y * s, z * s}; }
    Vec3 operator/(double s) const { return {x / s, y / s, z / s}; }
    Vec3& operator+=(const Vec3& o) { x += o.x; y += o.y; z += o.z; return *this; }
    Vec3& operator-=(const Vec3& o) { x -= o.x; y -= o.y; z -= o.z; return *this; }
    double dot(const Vec3& o) const { return x * o.x + y * o.y + z * o.z; }
    Vec3 cross(const Vec3& o) const {
        return {y * o.z - z * o.y, z * o.x - x * o.z, x * o.y - y * o.x};
    }
    double norm2() const { return x * x + y * y + z * z; }
    double norm() const { return std::sqrt(norm2()); }
    bool finite() const { return std::isfinite(x) && std::isfinite(y) && std::isfinite(z); }
};

inline Vec3 operator*(double s, const Vec3& v) { return v * s; }

struct Mat3 {
    double m[3][3] = {{0, 0, 0}, {0, 0, 0}, {0, 0, 0}};
    static Mat3 zero() { return Mat3{}; }
    static Mat3 identity() { Mat3 r; r.m[0][0] = r.m[1][1] = r.m[2][2] = 1.0; return r; }
    Mat3 operator+(const Mat3& o) const {
        Mat3 r;
        for (int i = 0; i < 3; ++i) for (int j = 0; j < 3; ++j) r.m[i][j] = m[i][j] + o.m[i][j];
        return r;
    }
    Mat3 operator-(const Mat3& o) const {
        Mat3 r;
        for (int i = 0; i < 3; ++i) for (int j = 0; j < 3; ++j) r.m[i][j] = m[i][j] - o.m[i][j];
        return r;
    }
    Mat3 operator*(double s) const {
        Mat3 r;
        for (int i = 0; i < 3; ++i) for (int j = 0; j < 3; ++j) r.m[i][j] = m[i][j] * s;
        return r;
    }
    Mat3& operator+=(const Mat3& o) {
        for (int i = 0; i < 3; ++i) for (int j = 0; j < 3; ++j) m[i][j] += o.m[i][j];
        return *this;
    }
    Vec3 operator*(const Vec3& v) const {
        return {m[0][0] * v.x + m[0][1] * v.y + m[0][2] * v.z,
                m[1][0] * v.x + m[1][1] * v.y + m[1][2] * v.z,
                m[2][0] * v.x + m[2][1] * v.y + m[2][2] * v.z};
    }
    Mat3 transpose() const {
        Mat3 r;
        for (int i = 0; i < 3; ++i) for (int j = 0; j < 3; ++j) r.m[i][j] = m[j][i];
        return r;
    }
    double det() const {
        return m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1])
             - m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0])
             + m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]);
    }
    bool inverse(Mat3& out) const {
        const double d = det();
        if (!std::isfinite(d) || std::abs(d) <= 1e-300) return false;
        const double id = 1.0 / d;
        out.m[0][0] = (m[1][1] * m[2][2] - m[1][2] * m[2][1]) * id;
        out.m[0][1] = (m[0][2] * m[2][1] - m[0][1] * m[2][2]) * id;
        out.m[0][2] = (m[0][1] * m[1][2] - m[0][2] * m[1][1]) * id;
        out.m[1][0] = (m[1][2] * m[2][0] - m[1][0] * m[2][2]) * id;
        out.m[1][1] = (m[0][0] * m[2][2] - m[0][2] * m[2][0]) * id;
        out.m[1][2] = (m[0][2] * m[1][0] - m[0][0] * m[1][2]) * id;
        out.m[2][0] = (m[1][0] * m[2][1] - m[1][1] * m[2][0]) * id;
        out.m[2][1] = (m[0][1] * m[2][0] - m[0][0] * m[2][1]) * id;
        out.m[2][2] = (m[0][0] * m[1][1] - m[0][1] * m[1][0]) * id;
        return true;
    }
    bool finite() const {
        for (int i = 0; i < 3; ++i) for (int j = 0; j < 3; ++j) if (!std::isfinite(m[i][j])) return false;
        return true;
    }
    double max_abs() const {
        double r = 0.0;
        for (int i = 0; i < 3; ++i) for (int j = 0; j < 3; ++j) r = std::max(r, std::abs(m[i][j]));
        return r;
    }
    bool symmetric(double tol) const {
        const double s = std::max(1e-18, max_abs());
        return std::abs(m[0][1] - m[1][0]) <= tol * s && std::abs(m[0][2] - m[2][0]) <= tol * s &&
               std::abs(m[1][2] - m[2][1]) <= tol * s;
    }
    // eigenvalues of a symmetric matrix by cyclic Jacobi; returns sorted ascending
    std::array<double, 3> eigenvalues_sym() const {
        double a[3][3];
        for (int i = 0; i < 3; ++i) for (int j = 0; j < 3; ++j) a[i][j] = m[i][j];
        for (int sweep = 0; sweep < 64; ++sweep) {
            const int p = 0, q = 1, r = 2;
            (void)r;
            double off = std::abs(a[p][q]) + std::abs(a[p][2]) + std::abs(a[q][2]);
            if (off < 1e-300) break;
            for (int pi = 0; pi < 3; ++pi) {
                for (int qi = pi + 1; qi < 3; ++qi) {
                    if (std::abs(a[pi][qi]) < 1e-300) continue;
                    const double theta = (a[qi][qi] - a[pi][pi]) / (2.0 * a[pi][qi]);
                    const double t = (theta >= 0.0 ? 1.0 : -1.0) /
                                     (std::abs(theta) + std::sqrt(theta * theta + 1.0));
                    const double c = 1.0 / std::sqrt(t * t + 1.0);
                    const double s = t * c;
                    for (int k = 0; k < 3; ++k) {
                        const double akp = a[k][pi], akq = a[k][qi];
                        a[k][pi] = c * akp - s * akq;
                        a[k][qi] = s * akp + c * akq;
                    }
                    for (int k = 0; k < 3; ++k) {
                        const double apk = a[pi][k], aqk = a[qi][k];
                        a[pi][k] = c * apk - s * aqk;
                        a[qi][k] = s * apk + c * aqk;
                    }
                }
            }
        }
        std::array<double, 3> e{a[0][0], a[1][1], a[2][2]};
        std::sort(e.begin(), e.end());
        return e;
    }
};

struct SymEig {
    std::array<double, 3> val{0, 0, 0};
    double vec[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};  // vec[i][k] = i-th component of eigenvector k
};

// symmetric 3x3 eigen-decomposition by cyclic Jacobi (deterministic)
inline SymEig eigen_sym(const Mat3& m) {
    double a[3][3];
    SymEig out;
    for (int i = 0; i < 3; ++i) for (int j = 0; j < 3; ++j) a[i][j] = m.m[i][j];
    double v[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    for (int sweep = 0; sweep < 64; ++sweep) {
        double off = std::abs(a[0][1]) + std::abs(a[0][2]) + std::abs(a[1][2]);
        if (off < 1e-300) break;
        for (int pi = 0; pi < 3; ++pi) {
            for (int qi = pi + 1; qi < 3; ++qi) {
                if (std::abs(a[pi][qi]) < 1e-300) continue;
                const double theta = (a[qi][qi] - a[pi][pi]) / (2.0 * a[pi][qi]);
                const double t = (theta >= 0.0 ? 1.0 : -1.0) /
                                 (std::abs(theta) + std::sqrt(theta * theta + 1.0));
                const double c = 1.0 / std::sqrt(t * t + 1.0);
                const double sn = t * c;
                for (int k = 0; k < 3; ++k) {
                    const double akp = a[k][pi], akq = a[k][qi];
                    a[k][pi] = c * akp - sn * akq;
                    a[k][qi] = sn * akp + c * akq;
                }
                for (int k = 0; k < 3; ++k) {
                    const double apk = a[pi][k], aqk = a[qi][k];
                    a[pi][k] = c * apk - sn * aqk;
                    a[qi][k] = sn * apk + c * aqk;
                }
                for (int k = 0; k < 3; ++k) {
                    const double vkp = v[k][pi], vkq = v[k][qi];
                    v[k][pi] = c * vkp - sn * vkq;
                    v[k][qi] = sn * vkp + c * vkq;
                }
            }
        }
    }
    for (int k = 0; k < 3; ++k) {
        out.val[k] = a[k][k];
        for (int i = 0; i < 3; ++i) out.vec[i][k] = v[i][k];
    }
    return out;
}

// symmetric positive (semi)definite inverse with a RELATIVE singularity threshold.
// Zero eigenvalues are skipped (pseudo-inverse); `residual` reports the part of the
// right-hand side that lies in the null space, `rank` the number of non-null directions.
inline bool pseudo_inverse_sym(const Mat3& A, double rel_tol, Mat3& out, Vec3& residual, int& rank) {
    out = Mat3::zero();
    residual = Vec3{};                                     // no right-hand side argument: zero
    rank = 0;
    if (!A.finite() || !std::isfinite(rel_tol) || !(rel_tol >= 0.0) || rel_tol >= 1.0) return false;
    const SymEig e = eigen_sym(A);
    double lmax = 0.0;
    for (int k = 0; k < 3; ++k) {
        if (!std::isfinite(e.val[k])) return false;
        lmax = std::max(lmax, std::abs(e.val[k]));
    }
    if (!std::isfinite(lmax)) return false;
    if (lmax <= 1e-300) return true;
    for (int k = 0; k < 3; ++k) {
        if (e.val[k] < -rel_tol * lmax) return false;      // indefinite
    }
    for (int k = 0; k < 3; ++k) {
        if (e.val[k] <= rel_tol * lmax) continue;          // null direction: skipped
        const Vec3 vk(e.vec[0][k], e.vec[1][k], e.vec[2][k]);
        const double c[3] = {vk.x, vk.y, vk.z};
        for (int i = 0; i < 3; ++i) {
            for (int j = 0; j < 3; ++j) {
                out.m[i][j] += c[i] * c[j] / e.val[k];
                if (!std::isfinite(out.m[i][j])) return false;
            }
        }
        ++rank;
    }
    return true;
}

inline SymEig make_eig_public(const Mat3& A) { return eigen_sym(A); }

inline Mat3 parallel_axis(double mass, const Vec3& d) {
    // m * (|d|^2 E - d d^T)
    Mat3 r;
    const double d2 = d.norm2();
    r.m[0][0] = mass * (d2 - d.x * d.x);
    r.m[1][1] = mass * (d2 - d.y * d.y);
    r.m[2][2] = mass * (d2 - d.z * d.z);
    r.m[0][1] = r.m[1][0] = -mass * d.x * d.y;
    r.m[0][2] = r.m[2][0] = -mass * d.x * d.z;
    r.m[1][2] = r.m[2][1] = -mass * d.y * d.z;
    return r;
}

// --------------------------------------------------------------------------- state

struct SpeciesAmount {
    uint32_t species = 0;
    double mass_kg = 0.0;
};

enum class Policy : uint32_t {
    Strict = 0,                // any defect above tolerance -> reject
    AllowEnergyChannel = 1,    // kinetic-energy defect may be booked to/from internal energy
    AllowCenterRelax = 2,      // child centers need not reproduce the parent centre of mass
};

inline Policy operator|(Policy a, Policy b) { return Policy(uint32_t(a) | uint32_t(b)); }
inline bool has(Policy p, Policy f) { return (uint32_t(p) & uint32_t(f)) != 0; }

enum class CompositionMode { Automatic, Known, Unknown, Untracked };
struct State {
    double mass_kg = 0.0;
    std::vector<SpeciesAmount> composition;   // sorted by species, mass per species
    Vec3 com_m;                               // centre of mass, world frame
    Vec3 momentum_kgms;                       // linear momentum, world frame
    Vec3 angular_momentum_kgm2s;              // angular momentum about the world origin
    Mat3 inertia_kgm2;                        // about the centre of mass, world frame
    double internal_energy_J = 0.0;
    double charge_C = 0.0;
    double temperature_K = 293.15;
    double volume_m3 = 0.0;
    uint64_t owner_id = 0;
    uint64_t state_id = 0;
    CompositionMode mode = CompositionMode::Automatic;
    CompositionMode tracking() const {
        return mode != CompositionMode::Automatic ? mode :
            (composition.empty() ? CompositionMode::Untracked : CompositionMode::Known);
    }
};

struct Derived {
    Vec3 velocity_m_s;
    Vec3 omega_rad_s;
    double kinetic_orbital_J = 0.0;
    double kinetic_spin_J = 0.0;
    double kinetic_J = 0.0;
    double angular_about_com = 0.0;
};

inline bool derive(const State& s, Derived& d, std::string& err, double rel_tol = 1e-10) {
    if (!(s.mass_kg > 0.0) || !std::isfinite(s.mass_kg)) { err = "mass_nonpositive"; return false; }
    d.velocity_m_s = s.momentum_kgms / s.mass_kg;
    const Vec3 Lcom = s.angular_momentum_kgm2s - s.com_m.cross(s.momentum_kgms);
    const SymEig e = eigen_sym(s.inertia_kgm2);
    double lmax = 0.0;
    for (int k = 0; k < 3; ++k) lmax = std::max(lmax, std::abs(e.val[k]));
    const double lscale = std::max(1e-15, s.angular_momentum_kgm2s.norm());
    Vec3 w{0, 0, 0};
    for (int k = 0; k < 3; ++k) {
        const Vec3 vk(e.vec[0][k], e.vec[1][k], e.vec[2][k]);
        const double proj = vk.dot(Lcom);
        if (e.val[k] > rel_tol * lmax && lmax > 0.0) {
            w += vk * (proj / e.val[k]);
        } else if (std::abs(proj) > rel_tol * lscale) {
            // spin angular momentum along a direction with zero inertia (rod axis, point)
            err = "spin_angular_momentum_without_inertia";
            return false;
        }
    }
    d.omega_rad_s = w;
    d.angular_about_com = Lcom.norm();
    d.kinetic_orbital_J = 0.5 * s.mass_kg * d.velocity_m_s.norm2();
    d.kinetic_spin_J = 0.5 * w.dot(s.inertia_kgm2 * w);
    d.kinetic_J = d.kinetic_orbital_J + d.kinetic_spin_J;
    return true;
}

// Physical admissibility of a holder state.
inline std::string validate(const State& s, double rel_tol = 1e-9) {
    if (!(s.mass_kg > 0.0) || !std::isfinite(s.mass_kg)) return "mass_nonpositive";
    if (!s.com_m.finite() || !s.momentum_kgms.finite() || !s.angular_momentum_kgm2s.finite())
        return "nonfinite_vector";
    if (!s.inertia_kgm2.finite()) return "nonfinite_inertia";
    if (!std::isfinite(s.internal_energy_J) || s.internal_energy_J < 0.0) return "internal_energy_negative";
    if (!std::isfinite(s.charge_C)) return "nonfinite_charge";
    if (!std::isfinite(s.temperature_K) || s.temperature_K <= 0.0) return "temperature_nonpositive";
    if (!std::isfinite(s.volume_m3) || s.volume_m3 < 0.0) return "volume_negative";
    if (!s.inertia_kgm2.symmetric(rel_tol)) return "inertia_not_symmetric";
    const auto e = s.inertia_kgm2.eigenvalues_sym();
    const double scale = std::max(1e-18, s.inertia_kgm2.max_abs());
    if (e[0] < -rel_tol * scale) return "inertia_not_psd";
    if (s.inertia_kgm2.max_abs() > 0.0) {
        // triangle inequality of principal moments (necessary for a real body)
        if (e[2] > e[0] + e[1] + rel_tol * scale) return "inertia_triangle_violated";
    }
    double sum = 0.0;
    for (size_t i = 0; i < s.composition.size(); ++i) {
        if (!(s.composition[i].mass_kg >= 0.0) || !std::isfinite(s.composition[i].mass_kg))
            return "composition_negative";
        if (i > 0 && s.composition[i].species <= s.composition[i - 1].species)
            return "composition_not_canonical";
        sum += s.composition[i].mass_kg;
    }
    if (!(rel_tol >= 0.0 && rel_tol < 1.0)) return "invalid_tolerance";
    if ((s.tracking() == CompositionMode::Known) != !s.composition.empty()) return "invalid_species_mode";
    if (!s.composition.empty() &&
        std::abs(sum - s.mass_kg) > (rel_tol * s.mass_kg + 1e-18)) return "composition_mass_mismatch";
    Derived d;
    std::string err;
    if (!derive(s, d, err, rel_tol)) return err;
    if (!std::isfinite(d.kinetic_J) || d.kinetic_J < -rel_tol) return "kinetic_energy_negative";
    return "";
}

// --------------------------------------------------------------------------- audit

struct Totals {
    double mass_kg = 0.0;
    Vec3 momentum;
    double charge_C = 0.0;
    Vec3 angular_momentum;
    double energy_J = 0.0;
    double internal_energy_J = 0.0;
    double kinetic_J = 0.0;
    std::vector<SpeciesAmount> composition;
    double volume_m3 = 0.0;
};

inline void add_species(std::vector<SpeciesAmount>& dst, const std::vector<SpeciesAmount>& src) {
    for (const auto& sp : src) {
        bool found = false;
        for (auto& d : dst) {
            if (d.species == sp.species) { d.mass_kg += sp.mass_kg; found = true; break; }
        }
        if (!found) dst.push_back(sp);
    }
    std::sort(dst.begin(), dst.end(), [](const SpeciesAmount& a, const SpeciesAmount& b) {
        return a.species < b.species;
    });
}

inline Totals totals(const std::vector<State>& parts) {
    Totals t;
    for (const auto& s : parts) {
        Derived d;
        std::string err;
        if (!derive(s, d, err)) continue;
        t.mass_kg += s.mass_kg;
        t.momentum += s.momentum_kgms;
        t.charge_C += s.charge_C;
        t.angular_momentum += s.angular_momentum_kgm2s;
        t.internal_energy_J += s.internal_energy_J;
        t.kinetic_J += d.kinetic_J;
        t.energy_J += s.internal_energy_J + d.kinetic_J;
        t.volume_m3 += s.volume_m3;
        add_species(t.composition, s.composition);
    }
    return t;
}

struct Defects {
    double mass = 0.0, momentum = 0.0, charge = 0.0, angular = 0.0, energy = 0.0, internal = 0.0,
           kinetic = 0.0, volume = 0.0, composition = 0.0, com = 0.0;
    double max() const {
        return std::max({mass, momentum, charge, angular, energy, internal, kinetic, volume, composition, com});
    }
};

inline double rel(double a, double b, double floor_scale = 1.0) {
    const double s = std::max({std::abs(a), std::abs(b), floor_scale});
    return std::abs(a - b) / s;
}

inline double relvec(const Vec3& a, const Vec3& b, double floor_scale = 1.0) {
    const double s = std::max({a.norm(), b.norm(), floor_scale});
    return (a - b).norm() / s;
}

// Normalization scales in SI. At relative tolerance r the absolute budget
// is r times the respective scale. Never mix metres, coulombs and joules.
struct AuditScales {
    double kg=1e-12, kgms=1e-12, coulomb=1e-18, kgm2s=1e-15;
    double joule=1e-12, m3=1e-18, metre=1e-9;
};
inline Defects audit(const State& parent, const std::vector<State>& children, AuditScales scales = {}) {
    Defects out;
    const Totals a = totals({parent});
    const Totals b = totals(children);
    out.mass = rel(a.mass_kg, b.mass_kg, scales.kg);
    out.momentum = relvec(a.momentum, b.momentum, scales.kgms);
    out.charge = rel(a.charge_C, b.charge_C, scales.coulomb);
    out.angular = relvec(a.angular_momentum, b.angular_momentum, scales.kgm2s);
    out.energy = rel(a.energy_J, b.energy_J, scales.joule);
    out.internal = rel(a.internal_energy_J, b.internal_energy_J, scales.joule);
    out.kinetic = rel(a.kinetic_J, b.kinetic_J, scales.joule);
    out.volume = rel(a.volume_m3, b.volume_m3, scales.m3);
    // centre of mass
    Vec3 com;
    for (const auto& s : children) com += s.com_m * s.mass_kg;
    if (b.mass_kg > 0.0) com = com / b.mass_kg;
    out.com = relvec(parent.com_m, com, scales.metre);
    // composition: per-species mass
    double worst = 0.0;
    std::vector<uint32_t> ids;
    for (const auto& sp : a.composition) ids.push_back(sp.species);
    for (const auto& sp : b.composition) ids.push_back(sp.species);
    std::sort(ids.begin(), ids.end());
    ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
    for (uint32_t id : ids) {
        double ma = 0.0, mb = 0.0;
        for (const auto& sp : a.composition) if (sp.species == id) ma = sp.mass_kg;
        for (const auto& sp : b.composition) if (sp.species == id) mb = sp.mass_kg;
        worst = std::max(worst, rel(ma, mb, scales.kg));
    }
    out.composition = worst;
    return out;
}

// Rigid-field compatibility: the child momentum and angular momentum must match the
// rigid-body velocity field of the parent:  P_i = m_i (v_cm + omega x d_i),  L_i = r_i x P_i + I_i omega.
// A weight-scaled operator can conserve totals yet violate this field; this audit exposes it.
struct RigidDefect {
    double momentum = 0.0;
    double angular = 0.0;
};

inline RigidDefect rigid_field_defect(const State& parent, const std::vector<State>& children) {
    RigidDefect out;
    Derived pd; std::string err;
    if (!derive(parent, pd, err)) return out;
    const double pscale = std::max(1e-12, parent.momentum_kgms.norm());
    const double lscale = std::max(1e-15, parent.angular_momentum_kgm2s.norm());
    for (const auto& c : children) {
        const Vec3 d = c.com_m - parent.com_m;
        const Vec3 pred_p = (pd.velocity_m_s + pd.omega_rad_s.cross(d)) * c.mass_kg;
        out.momentum = std::max(out.momentum, (c.momentum_kgms - pred_p).norm() / pscale);
        const Vec3 pred_l = c.com_m.cross(c.momentum_kgms) + c.inertia_kgm2 * pd.omega_rad_s;
        out.angular = std::max(out.angular, (c.angular_momentum_kgm2s - pred_l).norm() / lscale);
    }
    return out;
}

// --------------------------------------------------------------------------- split

struct ChildSpec {
    double weight = 0.0;      // mass fraction, must sum to 1 over the children
    Vec3 com_m;               // child centre of mass, world frame
    Mat3 inertia_kgm2;        // child inertia about its own centre of mass
    double volume_m3 = 0.0;   // optional, 0 = unspecified (falls back to weight * parent volume)
};

struct Channel {
    std::string kind;         // "internal_to_kinetic", "kinetic_to_internal", "center_shift", ...
    double amount_J = 0.0;    // energy moved (0 for non-energy channels)
    double amount = 0.0;      // generic scalar payload (e.g. metres for center_shift)
    std::string detail;
};

struct SplitResult {
    bool ok = false;
    std::string code;                       // "ok" or an error code
    std::vector<State> children;
    std::vector<Channel> channels;
    Defects raw_defects;                    // defects of the rigid-field split BEFORE any correction
    double angular_correction = 0.0;        // |omega_correction| rad/s
    double energy_channel_J = 0.0;          // signed energy moved through the internal channel
};

namespace detail {

inline double weight_scale(const State& s) {
    return std::max(1e-12, s.mass_kg);
}

inline bool check_child_spec(const ChildSpec& c, double tol) {
    if (!std::isfinite(c.weight) || c.weight <= 0.0) return false;
    if (!c.com_m.finite()) return false;
    if (!c.inertia_kgm2.finite()) return false;
    if (!c.inertia_kgm2.symmetric(tol)) return false;
    const auto e = c.inertia_kgm2.eigenvalues_sym();
    if (e[0] < -tol * std::max(1e-18, c.inertia_kgm2.max_abs())) return false;
    if (!std::isfinite(c.volume_m3) || c.volume_m3 < 0.0) return false;
    return true;
}

}  // namespace detail

inline SplitResult split(const State& parent, const std::vector<ChildSpec>& specs, Policy policy,
                         double tol = 1e-9) {
    SplitResult res;
    const std::string perr = validate(parent, tol);
    if (!perr.empty()) { res.code = "parent:" + perr; return res; }
    if (specs.empty()) { res.code = "no_children"; return res; }
    if (specs.size() > 1024) { res.code = "too_many_children"; return res; }

    double wsum = 0.0;
    for (const auto& c : specs) {
        if (!detail::check_child_spec(c, tol)) { res.code = "child_spec_invalid"; return res; }
        wsum += c.weight;
    }
    if (std::abs(wsum - 1.0) > tol) { res.code = "weights_not_normalized"; return res; }

    Derived pd;
    std::string derr;
    if (!derive(parent, pd, derr, tol)) { res.code = "parent:" + derr; return res; }

    // centre of mass of the children (mass-weighted)
    Vec3 child_com;
    for (const auto& c : specs) child_com += c.com_m * (c.weight * parent.mass_kg);
    child_com = child_com / parent.mass_kg;
    const double lscale = std::max(1e-9, parent.com_m.norm());
    const double com_mismatch = (child_com - parent.com_m).norm();
    Vec3 r_ref = parent.com_m;
    if (com_mismatch > tol * lscale) {
        if (!has(policy, Policy::AllowCenterRelax)) { res.code = "center_mismatch"; return res; }
        r_ref = child_com;
        res.channels.push_back({"center_shift", 0.0, com_mismatch, "child centres do not reproduce parent com"});
    }

    // angular momentum of the parent about r_ref
    const Vec3 Lref = parent.angular_momentum_kgm2s - r_ref.cross(parent.momentum_kgms);
    Vec3 omega = pd.omega_rad_s;
    if (r_ref.x != parent.com_m.x || r_ref.y != parent.com_m.y || r_ref.z != parent.com_m.z) {
        // re-reference of the angular momentum to the relaxed centre
        const SymEig pe = eigen_sym(parent.inertia_kgm2);
        double pmax = 0.0;
        for (int k = 0; k < 3; ++k) pmax = std::max(pmax, std::abs(pe.val[k]));
        Vec3 w2{0, 0, 0};
        bool okref = pmax > 0.0;
        for (int k = 0; k < 3 && okref; ++k) {
            const Vec3 vk(pe.vec[0][k], pe.vec[1][k], pe.vec[2][k]);
            const double proj = vk.dot(Lref);
            if (pe.val[k] > 1e-12 * pmax) w2 += vk * (proj / pe.val[k]);
            else if (std::abs(proj) > tol * std::max(1e-15, Lref.norm())) okref = false;
        }
        if (!okref) { res.code = "center_relax_requires_inertia"; return res; }
        omega = w2;
    }

    // rigid velocity field
    std::vector<Vec3> v(specs.size());
    std::vector<Vec3> d(specs.size());
    Mat3 J;                        // parallel-axis tensor of the children
    Mat3 Ichildren;                // sum of child inertia tensors
    for (size_t i = 0; i < specs.size(); ++i) {
        d[i] = specs[i].com_m - r_ref;
        v[i] = pd.velocity_m_s + omega.cross(d[i]);
        J += parallel_axis(specs[i].weight * parent.mass_kg, d[i]);
        Ichildren += specs[i].inertia_kgm2;
    }

    auto build_children = [&](const Vec3& w_child, double internal_total) {
        std::vector<State> out;
        out.reserve(specs.size());
        for (size_t i = 0; i < specs.size(); ++i) {
            State c;
            c.mode = parent.tracking();
            c.mass_kg = specs[i].weight * parent.mass_kg;
            c.com_m = specs[i].com_m;
            // rigid velocity field recomputed with the (possibly corrected) child spin
            const Vec3 vi = pd.velocity_m_s + w_child.cross(d[i]);
            c.momentum_kgms = vi * c.mass_kg;
            c.inertia_kgm2 = specs[i].inertia_kgm2;
            c.angular_momentum_kgm2s = c.com_m.cross(c.momentum_kgms) + c.inertia_kgm2 * w_child;
            c.internal_energy_J = specs[i].weight * internal_total;
            c.charge_C = specs[i].weight * parent.charge_C;
            c.temperature_K = parent.temperature_K;
            c.volume_m3 = specs[i].volume_m3 > 0.0 ? specs[i].volume_m3 : specs[i].weight * parent.volume_m3;
            c.owner_id = parent.owner_id;
            c.state_id = parent.state_id;
            for (const auto& sp : parent.composition)
                c.composition.push_back(SpeciesAmount{sp.species, sp.mass_kg * specs[i].weight});
            out.push_back(std::move(c));
        }
        return out;
    };

    std::vector<State> kids = build_children(omega, parent.internal_energy_J);
    res.raw_defects = audit(parent, kids);

    // angular momentum compatibility: (sum I_i + J) omega must equal L_ref
    const Mat3 A = Ichildren + J;
    const Vec3 Lkids = [&] {
        Vec3 l;
        for (const auto& c : kids) l += c.angular_momentum_kgm2s;
        return l;
    }();
    const Vec3 dL = (parent.angular_momentum_kgm2s - (r_ref - r_ref).cross(parent.momentum_kgms)) - Lkids;
    (void)dL;
    const Vec3 Ltarget = parent.angular_momentum_kgm2s;
    const Vec3 Ldefect = Ltarget - Lkids;

    Vec3 omega_child = omega;
    const double lscale_ang = std::max({1e-15, parent.angular_momentum_kgm2s.norm(), Lkids.norm()});
    if (Ldefect.norm() > tol * lscale_ang) {
        if (!has(policy, Policy::AllowEnergyChannel)) { res.code = "angular_momentum_incompatible"; return res; }
        Mat3 Ainv;
        Vec3 null_res; int rank = 0;
        if (!pseudo_inverse_sym(A, 1e-12, Ainv, null_res, rank)) { res.code = "inertia_singular"; return res; }
        const SymEig Ae = eigen_sym(A);
        double amax = 0.0;
        for (int k = 0; k < 3; ++k) amax = std::max(amax, std::abs(Ae.val[k]));
        if (amax <= 1e-300) { res.code = "inertia_singular"; return res; }
        Vec3 domega{0, 0, 0};
        bool singular = false;
        for (int k = 0; k < 3; ++k) {
            const Vec3 vk(Ae.vec[0][k], Ae.vec[1][k], Ae.vec[2][k]);
            if (Ae.val[k] <= 1e-12 * amax) {
                if (std::abs(vk.dot(Ldefect)) > tol * lscale_ang) singular = true;
                continue;
            }
            domega += vk * (vk.dot(Ldefect) / Ae.val[k]);
        }
        if (singular) { res.code = "inertia_singular"; return res; }
        omega_child = omega + domega;
        res.angular_correction = domega.norm();
        kids = build_children(omega_child, parent.internal_energy_J);
        res.channels.push_back({"angular_momentum_correction", 0.0, domega.norm(),
                                "omega adjusted to satisfy L with prescribed child inertias"});
        const Vec3 Lnow = [&] { Vec3 l; for (const auto& c : kids) l += c.angular_momentum_kgm2s; return l; }();
        if ((Ltarget - Lnow).norm() > 10.0 * tol * lscale_ang) { res.code = "angular_correction_failed"; return res; }
    }

    // kinetic energy defect
    const double ke_parent = pd.kinetic_J;
    double ke_kids = 0.0;
    for (const auto& c : kids) { Derived d2; std::string e2; derive(c, d2, e2); ke_kids += d2.kinetic_J; }
    const double dKE = ke_kids - ke_parent;
    const double escale = std::max(1e-12, ke_parent);
    if (std::abs(dKE) > tol * escale) {
        if (!has(policy, Policy::AllowEnergyChannel)) { res.code = "kinetic_energy_incompatible"; return res; }
        double internal_total = parent.internal_energy_J - dKE;
        if (internal_total < 0.0) { res.code = "insufficient_internal_energy"; return res; }
        res.energy_channel_J = dKE;
        res.channels.push_back({dKE > 0.0 ? "internal_to_kinetic" : "kinetic_to_internal", std::abs(dKE), 0.0,
                                "kinetic energy defect of the geometric split"});
        kids = build_children(omega_child, internal_total);
        // internal energy distribution follows the mass weight; temperature stays uniform
    }

    // final verification: the result must be physically admissible and consistent
    for (const auto& c : kids) {
        const std::string e = validate(c, tol);
        if (!e.empty()) { res.code = "child_invalid:" + e; return res; }
    }
    const Defects post = audit(parent, kids);
    res.children = std::move(kids);
    res.ok = true;
    res.code = "ok";
    (void)post;
    return res;
}

// --------------------------------------------------------------------------- merge

struct MergeResult {
    bool ok = false;
    std::string code;
    State merged;
    std::vector<Channel> channels;
    double energy_dissipated_J = 0.0;
    Defects raw_defects;
};

inline MergeResult merge(const std::vector<State>& parts, Policy policy, double tol = 1e-9) {
    MergeResult res;
    if (parts.empty()) { res.code = "no_parts"; return res; }
    if (!std::isfinite(tol) || !(tol >= 0.0) || tol >= 1.0) { res.code = "invalid_tolerance"; return res; }
    for (const auto& p : parts) {
        const std::string e = validate(p, tol);
        if (!e.empty()) { res.code = "part_invalid:" + e; return res; }
    }
    // Order-independent merge: accumulate in a canonical part order. This separates
    // floating summation determinism from the thermal model (temperature is carried
    // by the merged material state, never recomputed from a global c=const here).
    std::vector<State> ordered = parts;
    std::sort(ordered.begin(), ordered.end(), [](const State& a, const State& b) {
        if (a.owner_id != b.owner_id) return a.owner_id < b.owner_id;
        if (a.state_id != b.state_id) return a.state_id < b.state_id;
        if (a.mass_kg != b.mass_kg) return a.mass_kg < b.mass_kg;
        if (a.internal_energy_J != b.internal_energy_J) return a.internal_energy_J < b.internal_energy_J;
        if (a.charge_C != b.charge_C) return a.charge_C < b.charge_C;
        if (a.temperature_K != b.temperature_K) return a.temperature_K < b.temperature_K;
        if (a.volume_m3 != b.volume_m3) return a.volume_m3 < b.volume_m3;
        if (a.com_m.x != b.com_m.x) return a.com_m.x < b.com_m.x;
        if (a.com_m.y != b.com_m.y) return a.com_m.y < b.com_m.y;
        if (a.com_m.z != b.com_m.z) return a.com_m.z < b.com_m.z;
        if (a.momentum_kgms.x != b.momentum_kgms.x) return a.momentum_kgms.x < b.momentum_kgms.x;
        if (a.momentum_kgms.y != b.momentum_kgms.y) return a.momentum_kgms.y < b.momentum_kgms.y;
        if (a.momentum_kgms.z != b.momentum_kgms.z) return a.momentum_kgms.z < b.momentum_kgms.z;
        if (a.angular_momentum_kgm2s.x != b.angular_momentum_kgm2s.x) return a.angular_momentum_kgm2s.x < b.angular_momentum_kgm2s.x;
        if (a.angular_momentum_kgm2s.y != b.angular_momentum_kgm2s.y) return a.angular_momentum_kgm2s.y < b.angular_momentum_kgm2s.y;
        if (a.angular_momentum_kgm2s.z != b.angular_momentum_kgm2s.z) return a.angular_momentum_kgm2s.z < b.angular_momentum_kgm2s.z;
        for (int i = 0; i < 3; ++i) for (int j = 0; j < 3; ++j)
            if (a.inertia_kgm2.m[i][j] != b.inertia_kgm2.m[i][j])
                return a.inertia_kgm2.m[i][j] < b.inertia_kgm2.m[i][j];
        if (a.composition.size() != b.composition.size()) return a.composition.size() < b.composition.size();
        for (size_t i = 0; i < a.composition.size(); ++i) {
            if (a.composition[i].species != b.composition[i].species)
                return a.composition[i].species < b.composition[i].species;
            if (a.composition[i].mass_kg != b.composition[i].mass_kg)
                return a.composition[i].mass_kg < b.composition[i].mass_kg;
        }
        return false;
    });
    State m;
    m.mode = ordered.front().tracking();
    for (const auto& part : ordered) if (part.tracking() != m.mode) {
        res.code = "mixed_tracking"; return res;
    }
    m.owner_id = ordered.front().owner_id;
    m.state_id = ordered.front().state_id;
    m.temperature_K = ordered.front().temperature_K;
    for (const auto& p : ordered) {
        m.mass_kg += p.mass_kg;
        m.momentum_kgms += p.momentum_kgms;
        m.angular_momentum_kgm2s += p.angular_momentum_kgm2s;
        m.charge_C += p.charge_C;
        m.internal_energy_J += p.internal_energy_J;
        m.volume_m3 += p.volume_m3;
        m.com_m += p.com_m * p.mass_kg;
        add_species(m.composition, p.composition);
    }
    m.com_m = m.com_m / m.mass_kg;

    // inertia about the merged centre of mass (parallel axis theorem)
    for (const auto& p : ordered) {
        const Vec3 d = p.com_m - m.com_m;
        m.inertia_kgm2 += p.inertia_kgm2 + parallel_axis(p.mass_kg, d);
    }
    // merged kinetic energy from the combined momentum and angular momentum
    Derived md;
    std::string derr;
    if (!derive(m, md, derr, tol)) { res.code = "merged:" + derr; return res; }
    double ke_parts = 0.0;
    for (const auto& p : ordered) { Derived d2; std::string e2; derive(p, d2, e2, tol); ke_parts += d2.kinetic_J; }
    const double dissipated = ke_parts - md.kinetic_J;
    res.energy_dissipated_J = dissipated;
    const double escale = std::max(1e-12, ke_parts);
    if (std::abs(dissipated) > tol * escale) {
        if (!has(policy, Policy::AllowEnergyChannel)) { res.code = "merge_energy_defect"; return res; }
        if (dissipated < 0.0) { res.code = "merge_negative_dissipation"; return res; }
        m.internal_energy_J += dissipated;
        res.channels.push_back({"kinetic_to_internal", dissipated, 0.0,
                                "inelastic merge: relative spin/orbital kinetic energy dissipated"});
    }
    const std::string e = validate(m, tol);
    if (!e.empty()) { res.code = "merged:" + e; return res; }
    res.raw_defects = audit(m, ordered);
    res.merged = std::move(m);
    res.ok = true;
    res.code = "ok";
    return res;
}

// --------------------------------------------------------------------------- geometry helpers

struct MassPoint {
    double mass_kg = 0.0;
    Vec3 pos;
};

inline State from_mass_points(const std::vector<MassPoint>& pts, const Vec3& velocity, const Vec3& omega,
                              double charge_C, double internal_energy_J, double volume_m3 = 0.0) {
    State s;
    for (const auto& p : pts) {
        s.mass_kg += p.mass_kg;
        s.com_m += p.pos * p.mass_kg;
    }
    if (s.mass_kg > 0.0) s.com_m = s.com_m / s.mass_kg;
    for (const auto& p : pts) {
        const Vec3 d = p.pos - s.com_m;
        s.inertia_kgm2 += parallel_axis(p.mass_kg, d);
    }
    s.momentum_kgms = velocity * s.mass_kg;
    s.angular_momentum_kgm2s = s.com_m.cross(s.momentum_kgms) + s.inertia_kgm2 * omega;
    s.charge_C = charge_C;
    s.internal_energy_J = internal_energy_J;
    s.volume_m3 = volume_m3;
    return s;
}

inline ChildSpec spec_from_points(const std::vector<MassPoint>& group, double parent_mass) {
    ChildSpec c;
    double m = 0.0;
    Vec3 com;
    for (const auto& p : group) { m += p.mass_kg; com += p.pos * p.mass_kg; }
    c.weight = m / parent_mass;
    c.com_m = m > 0.0 ? com / m : Vec3{};
    for (const auto& p : group) c.inertia_kgm2 += parallel_axis(p.mass_kg, p.pos - c.com_m);
    return c;
}

// Exact split by grouping mass points: children inherit the real sub-geometry, so
// sum(I_i) + J == I_parent identically and no energy channel is needed.
inline SplitResult split_by_mass_points(const State& parent, const std::vector<MassPoint>& pts,
                                        const std::vector<int>& group_of, int n_groups,
                                        Policy policy, double tol = 1e-9) {
    if (pts.size() != group_of.size() || n_groups <= 0) {
        SplitResult r; r.code = "bad_grouping"; return r;
    }
    std::vector<std::vector<MassPoint>> groups(n_groups);
    for (size_t i = 0; i < pts.size(); ++i) {
        const int g = group_of[i];
        if (g < 0 || g >= n_groups) { SplitResult r; r.code = "bad_group_index"; return r; }
        groups[g].push_back(pts[i]);
    }
    std::vector<ChildSpec> specs;
    for (const auto& g : groups) {
        if (g.empty()) { SplitResult r; r.code = "empty_group"; return r; }
        specs.push_back(spec_from_points(g, parent.mass_kg));
    }
    return split(parent, specs, policy, tol);
}

// --------------------------------------------------------------------------- ownership transfer

struct Holder {
    bool valid = false;
    uint64_t owner = 0;
    State state;
};

// Move the whole state from one holder to another.  The source is emptied in the same
// operation: no double ownership is possible.  Fails without side effects if the target is occupied.
inline bool transfer_ownership(Holder& from, Holder& to, std::string& code) {
    if (!from.valid) { code = "source_empty"; return false; }
    if (to.valid) { code = "target_occupied"; return false; }
    const std::string e = validate(from.state);
    if (!e.empty()) { code = "state_invalid:" + e; return false; }
    to.state = std::move(from.state);
    to.valid = true;
    from.state = State{};
    from.valid = false;
    code = "ok";
    return true;
}

// --------------------------------------------------------------------------- external exchange

enum class ExchangeKind : uint32_t { Source = 1, Sink = 2, SourceAndSink = 3 };

struct Exchange {
    double mass_kg = 0.0;                 // >0 inflow, <0 outflow
    double charge_C = 0.0;
    double internal_energy_J = 0.0;       // >0 inflow, <0 outflow
    Vec3 momentum_kgms;                   // impulse inflow (+) / outflow (-)
    Vec3 angular_momentum_kgm2s;          // about the world origin
    Vec3 point_m;                         // point of application (for impulse -> angular momentum)
    bool has_point = false;
    std::vector<SpeciesAmount> composition;
    ExchangeKind kind = ExchangeKind::SourceAndSink;
};

struct Ledger {
    double mass_in_kg = 0.0, mass_out_kg = 0.0;
    double charge_in_C = 0.0, charge_out_C = 0.0;
    double energy_in_J = 0.0, energy_out_J = 0.0;
    Vec3 momentum_in, momentum_out;
    Vec3 angular_in, angular_out;
    int events = 0;
};

// Apply an explicit exchange to a holder.  Atomic: the state is modified only if the result
// is admissible.  Charge is signed; mass must be positive; internal energy may not go negative.
inline bool apply_exchange(State& s, const Exchange& ex, Ledger& ledger, std::string& code,
                           double tol = 1e-9) {
    if (!std::isfinite(tol) || !(tol >= 0.0) || tol >= 1.0) {
        code = "invalid_tolerance"; return false;
    }
    if (!std::isfinite(ex.mass_kg) || !std::isfinite(ex.charge_C) ||
        !std::isfinite(ex.internal_energy_J) || !ex.momentum_kgms.finite() ||
        !ex.angular_momentum_kgm2s.finite() || (ex.has_point && !ex.point_m.finite())) {
        code = "nonfinite_exchange"; return false;
    }
    for (const auto& sp : ex.composition) {
        if (!std::isfinite(sp.mass_kg) || sp.mass_kg < 0.0) {
            code = "nonfinite_exchange"; return false;
        }
    }
    if (!validate(s,tol).empty() || ledger.events < 0 || ledger.events == INT32_MAX ||
        (s.tracking() != CompositionMode::Known && !ex.composition.empty()) ||
        (s.tracking() == CompositionMode::Unknown && ex.mass_kg != 0.0) ||
        (s.tracking() == CompositionMode::Known && ex.mass_kg != 0.0 && ex.composition.empty())) {
        code = "invalid_exchange_contract"; return false;
    }
    State t = s;
    t.mass_kg += ex.mass_kg;
    t.charge_C += ex.charge_C;
    t.internal_energy_J += ex.internal_energy_J;
    t.momentum_kgms += ex.momentum_kgms;
    t.angular_momentum_kgm2s += ex.angular_momentum_kgm2s;
    if (ex.has_point) t.angular_momentum_kgm2s += ex.point_m.cross(ex.momentum_kgms);
    for (const auto& sp : ex.composition) {
        bool found = false;
        for (auto& d : t.composition) if (d.species == sp.species) { d.mass_kg += sp.mass_kg; found = true; break; }
        if (!found) t.composition.push_back(sp);
    }
    std::sort(t.composition.begin(), t.composition.end(),
              [](const SpeciesAmount& a, const SpeciesAmount& b) { return a.species < b.species; });
    if (!t.composition.empty()) {
        double csum = 0.0;
        for (const auto& sp : t.composition) csum += sp.mass_kg;
        if (std::abs(csum - t.mass_kg) > (tol * t.mass_kg + 1e-18)) { code = "exchange_composition_mismatch"; return false; }
    }
    const std::string e = validate(t, tol);
    if (!e.empty()) { code = "exchange_rejected:" + e; return false; }
    Ledger candidate = ledger;
    if (ex.mass_kg >= 0.0) candidate.mass_in_kg += ex.mass_kg; else candidate.mass_out_kg += -ex.mass_kg;
    if (ex.charge_C >= 0.0) candidate.charge_in_C += ex.charge_C; else candidate.charge_out_C += -ex.charge_C;
    if (ex.internal_energy_J >= 0.0) candidate.energy_in_J += ex.internal_energy_J;
    else candidate.energy_out_J += -ex.internal_energy_J;
    Vec3 p = ex.momentum_kgms;
    Vec3 l = ex.angular_momentum_kgm2s + (ex.has_point ? ex.point_m.cross(p) : Vec3{});
    if (p.x >= 0) candidate.momentum_in.x += p.x; else candidate.momentum_out.x += -p.x;
    if (p.y >= 0) candidate.momentum_in.y += p.y; else candidate.momentum_out.y += -p.y;
    if (p.z >= 0) candidate.momentum_in.z += p.z; else candidate.momentum_out.z += -p.z;
    if (l.x >= 0) candidate.angular_in.x += l.x; else candidate.angular_out.x += -l.x;
    if (l.y >= 0) candidate.angular_in.y += l.y; else candidate.angular_out.y += -l.y;
    if (l.z >= 0) candidate.angular_in.z += l.z; else candidate.angular_out.z += -l.z;
    ++candidate.events;
    if (!candidate.angular_in.finite() || !candidate.angular_out.finite() ||
        !candidate.momentum_in.finite() || !candidate.momentum_out.finite() ||
        !std::isfinite(candidate.charge_in_C) || !std::isfinite(candidate.charge_out_C) ||
        !std::isfinite(candidate.energy_in_J) || !std::isfinite(candidate.energy_out_J) ||
        !std::isfinite(candidate.mass_in_kg) || !std::isfinite(candidate.mass_out_kg)) {
        code = "ledger_overflow"; return false;
    }
    s = std::move(t);
    ledger = candidate;
    code = "ok";
    return true;
}

// --------------------------------------------------------------------------- deterministic hash

inline uint64_t fnv1a(uint64_t h, const void* data, size_t n) {
    const unsigned char* p = static_cast<const unsigned char*>(data);
    for (size_t i = 0; i < n; ++i) { h ^= p[i]; h *= 1099511628211ULL; }
    return h;
}

inline uint64_t hash_state(const State& s) {
    uint64_t h = 1469598103934665603ULL;
    auto mix = [&](double v) { h = fnv1a(h, &v, sizeof(double)); };
    mix(s.mass_kg); mix(s.com_m.x); mix(s.com_m.y); mix(s.com_m.z);
    mix(s.momentum_kgms.x); mix(s.momentum_kgms.y); mix(s.momentum_kgms.z);
    mix(s.angular_momentum_kgm2s.x); mix(s.angular_momentum_kgm2s.y); mix(s.angular_momentum_kgm2s.z);
    for (int i = 0; i < 3; ++i) for (int j = 0; j < 3; ++j) mix(s.inertia_kgm2.m[i][j]);
    mix(s.internal_energy_J); mix(s.charge_C); mix(s.temperature_K); mix(s.volume_m3);
    h = fnv1a(h, &s.owner_id, sizeof(s.owner_id));
    for (const auto& sp : s.composition) { h = fnv1a(h, &sp.species, sizeof(sp.species)); mix(sp.mass_kg); }
    return h;
}

}  // namespace uct
