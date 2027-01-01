// GRAND-CONVERGENCE-HAIKU-1 · SOURCE/matter_transfer.hpp · 02_MATTER item 1-3
//
// Portable conservative reference for representation transitions of matter:
//   particle  <-> cell <-> aggregate <-> remote <-> analytic
//
// Built on the real project header uct.hpp (read-only base): uct::State,
// uct::split / uct::merge / uct::derive / uct::validate.  No production file is
// changed.  Every operation is atomic: the result is built on copies and
// committed only if every check passes; on refusal nothing is modified.
//
// Conservation contract (checked in TESTS/matter_tests.cpp by an independent
// oracle, not by this header):
//   * mass per species (composition), total charge (signed, negative allowed),
//     linear momentum, angular momentum about the world origin, centre of mass,
//     volume, and  E = U + KE (+ m g z)  are preserved by every transition;
//   * a kinetic-energy defect is NEVER hidden: either the transition is refused
//     (Code::ke_unrealizable / inertia_unrealizable / center_mismatch) or the
//     defect is booked to an EXPLICIT channel (Ledger::ke_to_u_J / u_to_ke_J);
//   * an aggregate/cell carries only moments (mass, com, P, L, I, U, T, V,
//     composition) -- the microstate is NOT recoverable from it;
//     microstate_recoverable() is false and any request for it is refused with
//     Code::microstate_unavailable.
//
// Impossibility (item 2) is explicit: for a rigid moment state the spin kinetic
// energy for a given (I, L) is fixed at 0.5 L^T I^-1 L; a child decomposition
// whose inertia tensor cannot reach the parent KE with the available internal
// energy is impossible and is refused (strict) or booked to U (channel policy),
// never invented.  Inertia tensors must be physically realizable: PSD and
// principal moments satisfy the triangle inequality l_max <= l_mid + l_min
// (necessary and sufficient for a point-mass distribution).
//
// Evidence level: PASS_STANDALONE / CPU_TESTS_PASS (no UE, no GPU).
#pragma once

#include "uct.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace mt {

using uct::Mat3;
using uct::SpeciesAmount;
using uct::State;
using uct::Vec3;

// ------------------------------------------------------------------ reps / codes

enum class Rep : int { particle = 0, cell = 1, aggregate = 2, remote = 3, analytic = 4 };

inline const char* rep_name(Rep r) {
    switch (r) {
        case Rep::particle: return "particle";
        case Rep::cell: return "cell";
        case Rep::aggregate: return "aggregate";
        case Rep::remote: return "remote";
        case Rep::analytic: return "analytic";
    }
    return "?";
}

enum class Code : int {
    ok = 0,
    nonfinite,
    invalid_state,
    empty,
    out_of_region,
    center_mismatch,
    angular_incompatible,
    inertia_unrealizable,
    inertia_singular,
    ke_unrealizable,
    insufficient_internal_energy,
    microstate_unavailable,
    remote_invalid,
    remote_already_owned,
    unknown_remote,
    payload_conflict,
    invalid_seq,
    too_old,
    capacity,
    overflow,
};

inline const char* code_name(Code c) {
    switch (c) {
        case Code::ok: return "ok";
        case Code::nonfinite: return "nonfinite";
        case Code::invalid_state: return "invalid_state";
        case Code::empty: return "empty";
        case Code::out_of_region: return "out_of_region";
        case Code::center_mismatch: return "center_mismatch";
        case Code::angular_incompatible: return "angular_incompatible";
        case Code::inertia_unrealizable: return "inertia_unrealizable";
        case Code::inertia_singular: return "inertia_singular";
        case Code::ke_unrealizable: return "ke_unrealizable";
        case Code::insufficient_internal_energy: return "insufficient_internal_energy";
        case Code::microstate_unavailable: return "microstate_unavailable";
        case Code::remote_invalid: return "remote_invalid";
        case Code::remote_already_owned: return "remote_already_owned";
        case Code::unknown_remote: return "unknown_remote";
        case Code::payload_conflict: return "payload_conflict";
        case Code::invalid_seq: return "invalid_seq";
        case Code::too_old: return "too_old";
        case Code::capacity: return "capacity";
        case Code::overflow: return "overflow";
    }
    return "?";
}

// Energy policy of a transition:
//   strict  - any defect above tolerance is refused, nothing is booked;
//   channel - the defect is booked to the explicit Ledger (KE <-> U), and the
//             transition is refused if internal energy would go negative.
enum class EnergyPolicy : int { strict = 0, channel = 1 };

// The only way to "recover" a microstate would be to keep every particle; an
// aggregate/cell State does not carry them.  This is a compile-time statement.
constexpr bool microstate_recoverable = false;

inline Code microstate_query() { return Code::microstate_unavailable; }

// ------------------------------------------------------------------ box / ledger

struct Box {
    Vec3 lo{}, hi{};
};

inline bool box_ok(const Box& b) {
    return b.lo.finite() && b.hi.finite() && b.lo.x < b.hi.x && b.lo.y < b.hi.y && b.lo.z < b.hi.z;
}
// Half-open cells [lo, hi): a point exactly on hi belongs to the next cell.
inline bool box_contains(const Box& b, const Vec3& p) {
    return p.x >= b.lo.x && p.x < b.hi.x && p.y >= b.lo.y && p.y < b.hi.y && p.z >= b.lo.z && p.z < b.hi.z;
}
inline double box_volume(const Box& b) {
    return (b.hi.x - b.lo.x) * (b.hi.y - b.lo.y) * (b.hi.z - b.lo.z);
}

// Explicit channel ledger for one transition group.  All fields are SIGNED with
// the documented meaning; none of them is a hidden sink.
struct Ledger {
    double ke_to_u_J = 0.0;       // kinetic energy converted to internal (heat)
    double u_to_ke_J = 0.0;       // internal energy converted to kinetic
    double exchange_heat_J = 0.0; // + enters the group through the boundary
    double work_J = 0.0;          // + work done ON the group from outside
    double mass_in_kg = 0.0, mass_out_kg = 0.0;
    double charge_in_C = 0.0, charge_out_C = 0.0;
    // Internal conversion (KE <-> U) recorded by a closed transition; the
    // exchange_heat_J / work_J fields are signed boundary flows (external).
    double net_energy_J() const { return ke_to_u_J - u_to_ke_J + exchange_heat_J + work_J; }
    double internal_ke_change_J() const { return ke_to_u_J - u_to_ke_J; }
};

// ------------------------------------------------------------------ totals (own)

struct Totals {
    double mass_kg = 0.0, charge_C = 0.0;
    double internal_J = 0.0, kinetic_J = 0.0, potential_J = 0.0, energy_J = 0.0;
    Vec3 P{}, L{}, com{};
    double inertia_trace = 0.0;
    std::map<uint32_t, double> species;
    bool ok = true;
    std::string why;
};

// Independent kinetic energy: orbital 0.5 m v^2 + spin 0.5 Lc^T I^+ Lc.
// Returns false if Lc has a component along a null direction of I (the spin
// energy is then undefined for this moment state).
inline bool kinetic_energy_of(const State& s, double& out, std::string& why) {
    out = 0.0;
    why.clear();
    if (!(s.mass_kg > 0.0) || !std::isfinite(s.mass_kg)) { why = "mass"; return false; }
    if (!s.momentum_kgms.finite() || !s.angular_momentum_kgm2s.finite() || !s.com_m.finite()) {
        why = "nonfinite";
        return false;
    }
    const Vec3 v = s.momentum_kgms / s.mass_kg;
    const double ke_orb = 0.5 * s.mass_kg * v.norm2();
    const Vec3 Lc = s.angular_momentum_kgm2s - s.com_m.cross(s.momentum_kgms);
    const uct::SymEig e = uct::eigen_sym(s.inertia_kgm2);
    double lmax = 0.0;
    for (int k = 0; k < 3; ++k) lmax = std::max(lmax, std::abs(e.val[k]));
    const double lscale = std::max(1e-15, Lc.norm());
    double ke_spin = 0.0;
    for (int k = 0; k < 3; ++k) {
        const Vec3 vk(e.vec[0][k], e.vec[1][k], e.vec[2][k]);
        const double proj = vk.dot(Lc);
        if (lmax > 0.0 && e.val[k] > 1e-12 * lmax) {
            ke_spin += 0.5 * proj * proj / e.val[k];
        } else if (std::abs(proj) > 1e-12 * lscale) {
            why = "inertia_singular";
            return false;
        }
    }
    out = ke_orb + ke_spin;
    if (!std::isfinite(out)) { why = "nonfinite"; return false; }
    return true;
}

inline Totals totals_of(const std::vector<State>& parts, double gravity_z = 0.0) {
    Totals t;
    for (const auto& s : parts) {
        double ke = 0.0;
        std::string why;
        if (!kinetic_energy_of(s, ke, why)) {
            t.ok = false;
            t.why = why;
            return t;
        }
        t.mass_kg += s.mass_kg;
        t.charge_C += s.charge_C;
        t.P += s.momentum_kgms;
        t.L += s.angular_momentum_kgm2s;
        t.com += s.com_m * s.mass_kg;
        t.internal_J += s.internal_energy_J;
        t.kinetic_J += ke;
        t.inertia_trace += s.inertia_kgm2.m[0][0] + s.inertia_kgm2.m[1][1] + s.inertia_kgm2.m[2][2];
        for (const auto& sp : s.composition) t.species[sp.species] += sp.mass_kg;
        t.potential_J += (gravity_z != 0.0) ? s.mass_kg * gravity_z * s.com_m.z : 0.0;
    }
    if (t.mass_kg > 0.0) t.com = t.com / t.mass_kg;
    t.energy_J = t.internal_J + t.kinetic_J + t.potential_J;
    if (!std::isfinite(t.energy_J)) {
        t.ok = false;
        t.why = "overflow";
    }
    return t;
}

// ------------------------------------------------------------------ result

struct Result {
    Code code = Code::invalid_state;
    std::vector<State> out;
    Ledger led;
    double e_before = 0.0, e_after = 0.0;
    double ke_before = 0.0, ke_after = 0.0;
    std::string detail;
    bool ok() const { return code == Code::ok; }
};

// ------------------------------------------------------------------ inertia / KE checks

struct InertiaCheck {
    bool realizable = false;
    Code code = Code::invalid_state;
    double trace = 0.0;
    double principal[3] = {0, 0, 0};
    std::string detail;
};

// Necessary and sufficient for a (nonnegative) inertia tensor of a real
// point-mass body: symmetric, PSD, principal moments satisfy
//   l_max <= l_mid + l_min.  (Triangle inequality.)
inline InertiaCheck check_inertia(const Mat3& I, double mass, double rel_tol = 1e-9) {
    InertiaCheck c;
    if (!I.finite() || !std::isfinite(mass) || !(mass > 0.0)) { c.detail = "nonfinite"; c.code = Code::nonfinite; return c; }
    if (!I.symmetric(rel_tol)) { c.detail = "not_symmetric"; c.code = Code::inertia_unrealizable; return c; }
    const uct::SymEig e = uct::eigen_sym(I);
    const double scale = std::max(1e-18, std::abs(e.val[0]) + std::abs(e.val[1]) + std::abs(e.val[2]));
    double l[3] = {e.val[0], e.val[1], e.val[2]};
    std::sort(l, l + 3);
    c.principal[0] = l[0]; c.principal[1] = l[1]; c.principal[2] = l[2];
    c.trace = l[0] + l[1] + l[2];
    if (l[0] < -rel_tol * scale) { c.detail = "not_psd"; c.code = Code::inertia_unrealizable; return c; }
    if (l[2] > l[0] + l[1] + rel_tol * scale) {
        c.detail = "triangle_violated";
        c.code = Code::inertia_unrealizable;
        return c;
    }
    c.realizable = true;
    c.code = Code::ok;
    c.detail = "ok";
    return c;
}

// Minimum spin kinetic energy for a rigid moment state with inertia I and
// angular momentum Lc about the centre of mass:  0.5 * Lc^T I^+ Lc.
// Fails (singular) if Lc has a component in a null direction of I.
inline bool min_spin_ke(const Mat3& I, const Vec3& Lc, double& ke_min, std::string& why,
                        double rel_tol = 1e-12) {
    ke_min = 0.0;
    why.clear();
    const uct::SymEig e = uct::eigen_sym(I);
    double lmax = 0.0;
    for (int k = 0; k < 3; ++k) lmax = std::max(lmax, std::abs(e.val[k]));
    if (!(lmax > 0.0)) {
        if (Lc.norm() > 0.0) { why = "inertia_singular"; return false; }
        ke_min = 0.0;
        return true;
    }
    const double lscale = std::max(1e-15, Lc.norm());
    for (int k = 0; k < 3; ++k) {
        const Vec3 vk(e.vec[0][k], e.vec[1][k], e.vec[2][k]);
        const double proj = vk.dot(Lc);
        if (e.val[k] <= rel_tol * lmax) {
            if (std::abs(proj) > 1e-12 * lscale) { why = "inertia_singular"; return false; }
            continue;
        }
        ke_min += 0.5 * proj * proj / e.val[k];
    }
    return std::isfinite(ke_min);
}

enum class KeStatus : int { ok = 0, below_min, singular };

// For a moment state, spin KE is fixed by (I, Lc): KE_spin == 0.5 Lc^T I^+ Lc.
// A stated/required KE_spin below that bound is impossible (would need negative
// energy in the null distribution).  ke_gap = ke_min - ke_stated (> 0 = infeasible).
inline KeStatus check_spin_ke(const State& s, double& ke_min, double& ke_stated, std::string& why) {
    ke_min = ke_stated = 0.0;
    double ke = 0.0;
    if (!kinetic_energy_of(s, ke, why)) return KeStatus::singular;
    const Vec3 v = s.momentum_kgms / s.mass_kg;
    const double ke_orb = 0.5 * s.mass_kg * v.norm2();
    ke_stated = ke - ke_orb;
    const Vec3 Lc = s.angular_momentum_kgm2s - s.com_m.cross(s.momentum_kgms);
    if (!min_spin_ke(s.inertia_kgm2, Lc, ke_min, why)) return KeStatus::singular;
    return (ke_stated + 1e-9 * std::max(1.0, ke_min) < ke_min) ? KeStatus::below_min : KeStatus::ok;
}

// ------------------------------------------------------------------ merge (-> aggregate)

inline Code map_uct_code(const std::string& code) {
    if (code == "ok") return Code::ok;
    if (code.find("energy_defect") != std::string::npos ||
        code.find("kinetic_energy_incompatible") != std::string::npos) return Code::ke_unrealizable;
    if (code.find("insufficient_internal_energy") != std::string::npos) return Code::insufficient_internal_energy;
    if (code.find("angular_momentum_incompatible") != std::string::npos) return Code::angular_incompatible;
    if (code.find("center_mismatch") != std::string::npos) return Code::center_mismatch;
    if (code.find("inertia_singular") != std::string::npos) return Code::inertia_singular;
    if (code.find("inertia_triangle") != std::string::npos) return Code::inertia_unrealizable;
    if (code.find("no_parts") != std::string::npos || code.find("no_children") != std::string::npos) return Code::empty;
    if (code.find("overflow") != std::string::npos) return Code::overflow;
    return Code::invalid_state;
}

// Merge particles/cells into one aggregate State (moments only).
inline Result merge_particles(const std::vector<State>& parts, EnergyPolicy pol, double rel_tol = 1e-10) {
    Result r;
    if (parts.empty()) { r.code = Code::empty; r.detail = "no_parts"; return r; }
    for (const auto& p : parts) {
        const std::string e = uct::validate(p, rel_tol);
        if (!e.empty()) { r.code = Code::invalid_state; r.detail = "part:" + e; return r; }
    }
    const Totals tb = totals_of(parts);
    if (!tb.ok) { r.code = (tb.why == "overflow") ? Code::overflow : Code::nonfinite; r.detail = tb.why; return r; }
    r.e_before = tb.energy_J;
    r.ke_before = tb.kinetic_J;
    const uct::Policy up = (pol == EnergyPolicy::channel)
                               ? (uct::Policy::AllowEnergyChannel | uct::Policy::AllowCenterRelax)
                               : uct::Policy::Strict;
    const uct::MergeResult mr = uct::merge(parts, up, rel_tol);
    if (!mr.ok) {
        r.code = map_uct_code(mr.code);
        r.detail = mr.code;
        return r;
    }
    // uct::merge tolerates a defect within rel_tol; a negative value inside
    // that band is round-off and is clamped to 0, never booked as negative heat.
    if (mr.energy_dissipated_J < -rel_tol * std::max(1e-12, tb.kinetic_J)) {
        r.code = Code::ke_unrealizable;
        r.detail = "negative_dissipation";
        return r;
    }
    r.led.ke_to_u_J = (mr.energy_dissipated_J > 0.0) ? mr.energy_dissipated_J : 0.0;
    const Totals ta = totals_of({mr.merged});
    if (!ta.ok) { r.code = Code::invalid_state; r.detail = "merged:" + ta.why; return r; }
    r.e_after = ta.energy_J;
    r.ke_after = ta.kinetic_J;
    // Closed transition: E_after == E_before and the KE change is exactly the
    // recorded internal channel (KE -> U, no hidden sink, no hidden source).
    const double escale = std::max(1.0, std::abs(tb.energy_J));
    const double kscale = std::max(1.0, std::abs(tb.kinetic_J));
    if (std::abs(ta.energy_J - tb.energy_J) > 64.0 * rel_tol * escale ||
        std::abs(r.led.internal_ke_change_J() - (tb.kinetic_J - ta.kinetic_J)) > 64.0 * rel_tol * kscale) {
        r.code = Code::overflow;
        r.detail = "ledger_not_closed";
        return r;
    }
    r.out = {mr.merged};
    r.code = Code::ok;
    return r;
}

// ------------------------------------------------------------------ split (aggregate -> particles)

// Split a state into children with prescribed weights / centres / inertias.
// Uses uct::split for the geometry and the rigid velocity field; verifies the
// totals independently.  Strict: any KE/angular/centre defect is refused.
// Channel: KE defect is booked to U; angular correction is explicit in detail.
inline Result split_state(const State& parent, const std::vector<uct::ChildSpec>& specs,
                          EnergyPolicy pol, double rel_tol = 1e-10) {
    Result r;
    const std::string pe = uct::validate(parent, rel_tol);
    if (!pe.empty()) { r.code = Code::invalid_state; r.detail = "parent:" + pe; return r; }
    if (specs.empty()) { r.code = Code::empty; r.detail = "no_children"; return r; }
    const Totals tb = totals_of({parent});
    if (!tb.ok) { r.code = Code::nonfinite; r.detail = tb.why; return r; }
    r.e_before = tb.energy_J;
    r.ke_before = tb.kinetic_J;
    const uct::Policy up = (pol == EnergyPolicy::channel)
                               ? (uct::Policy::AllowEnergyChannel)
                               : uct::Policy::Strict;
    const uct::SplitResult sr = uct::split(parent, specs, up, rel_tol);
    if (!sr.ok) {
        r.code = map_uct_code(sr.code);
        r.detail = sr.code;
        return r;
    }
    // uct::split energy_channel_J = dKE = KE_children - KE_parent.
    if (sr.energy_channel_J > 0.0) r.led.u_to_ke_J = sr.energy_channel_J;
    else if (sr.energy_channel_J < 0.0) r.led.ke_to_u_J = -sr.energy_channel_J;
    if (std::abs(sr.angular_correction) > 0.0) r.detail = "angular_correction=" + std::to_string(sr.angular_correction);
    const Totals ta = totals_of(sr.children);
    if (!ta.ok) { r.code = Code::nonfinite; r.detail = ta.why; return r; }
    r.e_after = ta.energy_J;
    r.ke_after = ta.kinetic_J;
    const double escale = std::max(1.0, std::abs(tb.energy_J));
    const double kscale = std::max(1.0, std::abs(tb.kinetic_J));
    if (std::abs(ta.energy_J - tb.energy_J) > 64.0 * rel_tol * escale ||
        std::abs(r.led.internal_ke_change_J() - (tb.kinetic_J - ta.kinetic_J)) > 64.0 * rel_tol * kscale) {
        r.code = Code::ke_unrealizable;
        r.detail = "ledger_not_closed";
        return r;
    }
    // Composition / charge / mass checks (in addition to uct::audit inside split).
    const Totals a = tb, b = ta;
    if (std::abs(a.mass_kg - b.mass_kg) > rel_tol * std::max(1.0, a.mass_kg)) {
        r.code = Code::invalid_state; r.detail = "mass"; return r;
    }
    if (std::abs(a.charge_C - b.charge_C) > rel_tol * std::max(1.0, std::abs(a.charge_C))) {
        r.code = Code::invalid_state; r.detail = "charge"; return r;
    }
    if ((a.P - b.P).norm() > rel_tol * std::max(1.0, a.P.norm())) {
        r.code = Code::invalid_state; r.detail = "momentum"; return r;
    }
    if ((a.L - b.L).norm() > rel_tol * std::max(1.0, a.L.norm())) {
        r.code = Code::invalid_state; r.detail = "angular"; return r;
    }
    if ((a.com - b.com).norm() > rel_tol * std::max(1.0, a.com.norm())) {
        r.code = Code::center_mismatch; r.detail = "com"; return r;
    }
    if (a.species.size() != b.species.size()) { r.code = Code::invalid_state; r.detail = "species"; return r; }
    for (const auto& kv : a.species) {
        auto it = b.species.find(kv.first);
        if (it == b.species.end() ||
            std::abs(it->second - kv.second) > rel_tol * std::max(1.0, kv.second)) {
            r.code = Code::invalid_state; r.detail = "species_mass"; return r;
        }
    }
    r.out = sr.children;
    r.code = Code::ok;
    return r;
}

// ------------------------------------------------------------------ cell transitions

struct Cell {
    Box box;
    State st;
    uint64_t count = 0;
    bool has_matter = false;
};

struct CellResult {
    Code code = Code::empty;
    Cell cell;
    Ledger led;
    double e_before = 0.0, e_after = 0.0;
    std::string detail;
    bool ok() const { return code == Code::ok; }
};

// particle -> cell: all particles must lie inside the half-open box; otherwise
// the transition is refused atomically (Code::out_of_region).
inline CellResult particles_to_cell(const std::vector<State>& parts, const Box& box, EnergyPolicy pol,
                                   double rel_tol = 1e-10) {
    CellResult cr;
    cr.cell.box = box;
    if (!box_ok(box)) { cr.code = Code::out_of_region; cr.detail = "bad_box"; return cr; }
    if (parts.empty()) { cr.code = Code::empty; cr.detail = "no_parts"; return cr; }
    for (size_t i = 0; i < parts.size(); ++i) {
        if (!box_contains(box, parts[i].com_m)) {
            cr.code = Code::out_of_region;
            cr.detail = "particle " + std::to_string(i) + " outside the cell";
            return cr;
        }
    }
    const Totals tb = totals_of(parts);
    if (!tb.ok) { cr.code = Code::nonfinite; cr.detail = tb.why; return cr; }
    cr.e_before = tb.energy_J;
    Result mr = merge_particles(parts, pol, rel_tol);
    if (!mr.ok()) { cr.code = mr.code; cr.detail = mr.detail; return cr; }
    cr.cell.st = mr.out[0];
    cr.cell.count = parts.size();
    cr.cell.has_matter = true;
    cr.led = mr.led;
    cr.e_after = mr.e_after;
    cr.code = Code::ok;
    return cr;
}

// Deterministic representative distribution of a cell into nx*ny*nz particles.
// The grid centres are shifted so that the mass-weighted centre of mass equals
// the parent's; each child is a sphere of the sub-cell volume (inertia
// 2/5 m r^2).  This reproduces the moments, NOT the microstate: any internal
// distribution that fits the same moments is physically indistinguishable in
// this representation.
inline Result cell_to_particles(const Cell& c, int nx, int ny, int nz, EnergyPolicy pol,
                                double rel_tol = 1e-10) {
    Result r;
    if (!c.has_matter || c.count == 0) { r.code = Code::empty; r.detail = "empty_cell"; return r; }
    if (!box_ok(c.box)) { r.code = Code::out_of_region; r.detail = "bad_box"; return r; }
    if (nx <= 0 || ny <= 0 || nz <= 0 || static_cast<long long>(nx) * ny * nz > 1024) {
        r.code = Code::capacity; r.detail = "bad_grid"; return r;
    }
    const int n = nx * ny * nz;
    const Vec3 size = c.box.hi - c.box.lo;
    const Vec3 dx(size.x / nx, size.y / ny, size.z / nz);
    std::vector<Vec3> pos;
    pos.reserve(n);
    Vec3 mean{0, 0, 0};
    for (int i = 0; i < nx; ++i)
        for (int j = 0; j < ny; ++j)
            for (int k = 0; k < nz; ++k) {
                const Vec3 p(c.box.lo.x + (i + 0.5) * dx.x, c.box.lo.y + (j + 0.5) * dx.y,
                             c.box.lo.z + (k + 0.5) * dx.z);
                pos.push_back(p);
                mean += p;
            }
    mean = mean / static_cast<double>(n);
    const Vec3 shift = c.st.com_m - mean;   // preserves COM exactly
    for (auto& p : pos) p += shift;
    const double w = 1.0 / static_cast<double>(n);
    const double vchild = (c.st.volume_m3 > 0.0) ? c.st.volume_m3 / static_cast<double>(n) : 0.0;
    double radius = 0.0;
    if (vchild > 0.0) radius = std::cbrt(3.0 * vchild / (4.0 * 3.14159265358979323846));
    const double Iiso = (2.0 / 5.0) * (w * c.st.mass_kg) * radius * radius;
    std::vector<uct::ChildSpec> specs;
    specs.reserve(static_cast<size_t>(n));
    for (int idx = 0; idx < n; ++idx) {
        uct::ChildSpec sp;
        sp.weight = w;
        sp.com_m = pos[static_cast<size_t>(idx)];
        sp.inertia_kgm2 = Mat3::zero();
        sp.inertia_kgm2.m[0][0] = sp.inertia_kgm2.m[1][1] = sp.inertia_kgm2.m[2][2] = Iiso;
        sp.volume_m3 = vchild;
        specs.push_back(sp);
    }
    return split_state(c.st, specs, pol, rel_tol);
}

// Partition particles into a grid of cells over the box.  Particles outside the
// box are an error (out_of_region); boundary convention is half-open [lo,hi).
struct GridPartition {
    Code code = Code::ok;
    std::vector<Cell> cells;
    std::vector<size_t> unassigned;
    std::string detail;
};
inline GridPartition partition_to_cells(const std::vector<State>& parts, const Box& box, int nx, int ny,
                                       int nz, EnergyPolicy pol, double rel_tol = 1e-10) {
    GridPartition g;
    if (!box_ok(box) || nx <= 0 || ny <= 0 || nz <= 0) { g.code = Code::out_of_region; g.detail = "bad_grid"; return g; }
    const Vec3 size = box.hi - box.lo;
    const Vec3 d(size.x / nx, size.y / ny, size.z / nz);
    std::vector<std::vector<State>> bucket(static_cast<size_t>(nx * ny * nz));
    for (size_t i = 0; i < parts.size(); ++i) {
        const Vec3& p = parts[i].com_m;
        if (!box_contains(box, p)) { g.unassigned.push_back(i); continue; }
        int ix = static_cast<int>((p.x - box.lo.x) / d.x);
        int iy = static_cast<int>((p.y - box.lo.y) / d.y);
        int iz = static_cast<int>((p.z - box.lo.z) / d.z);
        ix = std::clamp(ix, 0, nx - 1);
        iy = std::clamp(iy, 0, ny - 1);
        iz = std::clamp(iz, 0, nz - 1);
        bucket[static_cast<size_t>((ix * ny + iy) * nz + iz)].push_back(parts[i]);
    }
    if (!g.unassigned.empty()) { g.code = Code::out_of_region; g.detail = "particles outside the box"; return g; }
    for (int ix = 0; ix < nx; ++ix)
        for (int iy = 0; iy < ny; ++iy)
            for (int iz = 0; iz < nz; ++iz) {
                const size_t idx = static_cast<size_t>((ix * ny + iy) * nz + iz);
                Cell c;
                c.box.lo = Vec3(box.lo.x + ix * d.x, box.lo.y + iy * d.y, box.lo.z + iz * d.z);
                c.box.hi = Vec3(box.lo.x + (ix + 1) * d.x, box.lo.y + (iy + 1) * d.y, box.lo.z + (iz + 1) * d.z);
                if (bucket[idx].empty()) { g.cells.push_back(c); continue; }
                CellResult cr = particles_to_cell(bucket[idx], c.box, pol, rel_tol);
                if (!cr.ok()) { g.code = cr.code; g.detail = cr.detail; return g; }
                g.cells.push_back(cr.cell);
            }
    g.code = Code::ok;
    return g;
}

// ------------------------------------------------------------------ remote

inline uint64_t state_digest(const State& s) {
    // Canonical bitwise hash: every scalar field and the species list.  -0.0 is
    // normalized to +0.0 so that equal states hash equal.
    uint64_t h = 1469598103934665603ULL;
    auto mix = [&h](const void* data, size_t n) {
        const unsigned char* p = static_cast<const unsigned char*>(data);
        for (size_t i = 0; i < n; ++i) { h ^= p[i]; h *= 1099511628211ULL; }
    };
    auto mixd = [&mix](double x) {
        if (x == 0.0) x = 0.0;
        mix(&x, sizeof x);
    };
    mixd(s.mass_kg); mixd(s.charge_C); mixd(s.internal_energy_J); mixd(s.temperature_K); mixd(s.volume_m3);
    mixd(s.com_m.x); mixd(s.com_m.y); mixd(s.com_m.z);
    mixd(s.momentum_kgms.x); mixd(s.momentum_kgms.y); mixd(s.momentum_kgms.z);
    mixd(s.angular_momentum_kgm2s.x); mixd(s.angular_momentum_kgm2s.y); mixd(s.angular_momentum_kgm2s.z);
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j) mixd(s.inertia_kgm2.m[i][j]);
    mix(&s.owner_id, sizeof s.owner_id);
    mix(&s.state_id, sizeof s.state_id);
    const uint32_t n = static_cast<uint32_t>(s.composition.size());
    mix(&n, sizeof n);
    for (const auto& sp : s.composition) { mix(&sp.species, sizeof sp.species); mixd(sp.mass_kg); }
    return h;
}

struct Remote {
    uint64_t world = 0, id = 0, gen = 0, epoch = 0;
    uint64_t hash = 0;
    Rep rep = Rep::remote;
    State st;
};

inline Result to_remote(const State& s, uint64_t world, uint64_t id, uint64_t gen, uint64_t epoch,
                        double rel_tol = 1e-10) {
    Result r;
    const std::string e = uct::validate(s, rel_tol);
    if (!e.empty()) { r.code = Code::invalid_state; r.detail = e; return r; }
    if (world == 0 || id == 0) { r.code = Code::remote_invalid; r.detail = "zero_token"; return r; }
    const Totals t = totals_of({s});
    if (!t.ok) { r.code = Code::nonfinite; r.detail = t.why; return r; }
    r.e_before = r.e_after = t.energy_J;
    r.ke_before = r.ke_after = t.kinetic_J;
    r.out = {s};
    r.code = Code::ok;
    r.detail = "world=" + std::to_string(world) + " id=" + std::to_string(id) + " gen=" + std::to_string(gen) +
               " epoch=" + std::to_string(epoch) + " hash=" + std::to_string(state_digest(s));
    return r;
}

inline Result from_remote(const Remote& r, uint64_t world, uint64_t id, uint64_t gen, uint64_t epoch,
                          double rel_tol = 1e-10) {
    Result out;
    if (r.world != world || r.id != id || r.gen != gen || r.epoch != epoch) {
        out.code = Code::remote_invalid;
        out.detail = "token_mismatch";
        return out;
    }
    if (r.hash != state_digest(r.st)) {
        out.code = Code::remote_invalid;
        out.detail = "hash_mismatch";
        return out;
    }
    const std::string e = uct::validate(r.st, rel_tol);
    if (!e.empty()) { out.code = Code::invalid_state; out.detail = e; return out; }
    const Totals t = totals_of({r.st});
    if (!t.ok) { out.code = Code::nonfinite; out.detail = t.why; return out; }
    out.e_before = out.e_after = t.energy_J;
    out.ke_before = out.ke_after = t.kinetic_J;
    out.out = {r.st};
    out.code = Code::ok;
    return out;
}

// Ownership registry for remote holders: a token can be delivered once; a
// second delivery without release is refused (remote_already_owned); releasing
// an unknown token is refused (unknown_remote).
class RemoteRegistry {
public:
    struct Entry { uint64_t epoch = 0; uint64_t hash = 0; bool owned = false; };
    Code claim(const Remote& r) {
        const auto key = std::make_tuple(r.world, r.id, r.gen);
        auto it = map_.find(key);
        if (it != map_.end()) {
            if (it->second.owned) return Code::remote_already_owned;
            if (it->second.epoch != r.epoch || it->second.hash != r.hash) return Code::remote_invalid;
            it->second.owned = true;
            return Code::ok;
        }
        map_[key] = Entry{r.epoch, r.hash, true};
        return Code::ok;
    }
    Code release(const Remote& r) {
        const auto key = std::make_tuple(r.world, r.id, r.gen);
        auto it = map_.find(key);
        if (it == map_.end() || it->second.hash != r.hash) return Code::unknown_remote;
        if (!it->second.owned) return Code::unknown_remote;
        it->second.owned = false;
        return Code::ok;
    }
    bool owned(uint64_t world, uint64_t id, uint64_t gen) const {
        const auto key = std::make_tuple(world, id, gen);
        auto it = map_.find(key);
        return it != map_.end() && it->second.owned;
    }
    size_t size() const { return map_.size(); }

private:
    std::map<std::tuple<uint64_t, uint64_t, uint64_t>, Entry> map_;
};

// ------------------------------------------------------------------ analytic

constexpr double kPi = 3.14159265358979323846;

struct AnalyticSphere {
    Vec3 c{};
    double R = 0.0;
    double density_kgm3 = 0.0;
    Vec3 v0{};
    Vec3 omega{};
    double specific_u_Jkg = 0.0;
    double charge_C = 0.0;
    uint32_t species = 1;
    double temperature_K = 293.15;
};

struct AnalyticBox {
    Box box;
    double density_kgm3 = 0.0;
    Vec3 v0{};
    Vec3 omega{};
    double specific_u_Jkg = 0.0;
    double charge_C = 0.0;
    uint32_t species = 1;
    double temperature_K = 293.15;
};

inline bool sphere_valid(const AnalyticSphere& a) {
    return a.c.finite() && std::isfinite(a.R) && a.R > 0.0 && std::isfinite(a.density_kgm3) &&
           a.density_kgm3 > 0.0 && a.v0.finite() && a.omega.finite() && std::isfinite(a.specific_u_Jkg) &&
           a.specific_u_Jkg >= 0.0 && std::isfinite(a.charge_C) && std::isfinite(a.temperature_K) &&
           a.temperature_K > 0.0;
}
inline bool box_analytic_valid(const AnalyticBox& a) {
    return box_ok(a.box) && std::isfinite(a.density_kgm3) && a.density_kgm3 > 0.0 && a.v0.finite() &&
           a.omega.finite() && std::isfinite(a.specific_u_Jkg) && a.specific_u_Jkg >= 0.0 &&
           std::isfinite(a.charge_C) && std::isfinite(a.temperature_K) && a.temperature_K > 0.0;
}

// Exact moments of a uniform rotating sphere:
//   m = rho * 4/3 pi R^3, I = 2/5 m R^2 * E, P = m v0,
//   L = c x P + I omega, U = m * u, charge = a.charge_C.
inline State from_sphere(const AnalyticSphere& a, Code* code = nullptr) {
    State s;
    if (!sphere_valid(a)) { if (code) *code = Code::invalid_state; return s; }
    const double V = 4.0 / 3.0 * kPi * a.R * a.R * a.R;
    s.mass_kg = a.density_kgm3 * V;
    s.volume_m3 = V;
    s.com_m = a.c;
    s.inertia_kgm2 = Mat3::zero();
    const double I = 0.4 * s.mass_kg * a.R * a.R;
    s.inertia_kgm2.m[0][0] = s.inertia_kgm2.m[1][1] = s.inertia_kgm2.m[2][2] = I;
    s.momentum_kgms = a.v0 * s.mass_kg;
    s.angular_momentum_kgm2s = a.c.cross(s.momentum_kgms) + s.inertia_kgm2 * a.omega;
    s.internal_energy_J = s.mass_kg * a.specific_u_Jkg;
    s.charge_C = a.charge_C;
    s.temperature_K = a.temperature_K;
    s.mode = uct::CompositionMode::Known;
    s.composition = {SpeciesAmount{a.species, s.mass_kg}};
    if (code) *code = Code::ok;
    return s;
}

// Exact moments of a uniform rotating box:
//   m = rho * dx dy dz, com = centre,
//   I = m/12 * diag(dy^2+dz^2, dx^2+dz^2, dx^2+dy^2)  (box axes = world axes),
//   P = m v0, L = com x P + I omega, U = m * u.
inline State from_box(const AnalyticBox& a, Code* code = nullptr) {
    State s;
    if (!box_analytic_valid(a)) { if (code) *code = Code::invalid_state; return s; }
    const Vec3 size = a.box.hi - a.box.lo;
    const double V = size.x * size.y * size.z;
    s.mass_kg = a.density_kgm3 * V;
    s.volume_m3 = V;
    s.com_m = (a.box.lo + a.box.hi) * 0.5;
    s.inertia_kgm2 = Mat3::zero();
    s.inertia_kgm2.m[0][0] = s.mass_kg / 12.0 * (size.y * size.y + size.z * size.z);
    s.inertia_kgm2.m[1][1] = s.mass_kg / 12.0 * (size.x * size.x + size.z * size.z);
    s.inertia_kgm2.m[2][2] = s.mass_kg / 12.0 * (size.x * size.x + size.y * size.y);
    s.momentum_kgms = a.v0 * s.mass_kg;
    s.angular_momentum_kgm2s = s.com_m.cross(s.momentum_kgms) + s.inertia_kgm2 * a.omega;
    s.internal_energy_J = s.mass_kg * a.specific_u_Jkg;
    s.charge_C = a.charge_C;
    s.temperature_K = a.temperature_K;
    s.mode = uct::CompositionMode::Known;
    s.composition = {SpeciesAmount{a.species, s.mass_kg}};
    if (code) *code = Code::ok;
    return s;
}

// Grid sampling of the analytic box: n = nx*ny*nz point particles with equal
// masses, positions at sub-cell centres (deterministic), rigid velocity field
// v0 + omega x (r - c).  Charge and composition are shared by mass.  The
// quadrature error of the inertia (and KE) is O(h^2); it is reported, never
// hidden -- strict policy refuses if the moment mismatch exceeds rel_tol.
inline Result analytic_box_to_particles(const AnalyticBox& a, int nx, int ny, int nz, EnergyPolicy pol,
                                        double rel_tol = 1e-10) {
    Result r;
    if (!box_analytic_valid(a)) { r.code = Code::invalid_state; r.detail = "analytic_invalid"; return r; }
    if (nx <= 0 || ny <= 0 || nz <= 0 || static_cast<long long>(nx) * ny * nz > 1024) {
        r.code = Code::capacity; r.detail = "bad_grid"; return r;
    }
    const State parent = from_box(a, nullptr);
    const Totals tb = totals_of({parent});
    r.e_before = tb.energy_J; r.ke_before = tb.kinetic_J;
    const int n = nx * ny * nz;
    const Vec3 size = a.box.hi - a.box.lo;
    const Vec3 d(size.x / nx, size.y / ny, size.z / nz);
    const double w = 1.0 / static_cast<double>(n);
    std::vector<uct::ChildSpec> specs;
    specs.reserve(static_cast<size_t>(n));
    for (int i = 0; i < nx; ++i)
        for (int j = 0; j < ny; ++j)
            for (int k = 0; k < nz; ++k) {
                uct::ChildSpec sp;
                sp.weight = w;
                sp.com_m = Vec3(a.box.lo.x + (i + 0.5) * d.x, a.box.lo.y + (j + 0.5) * d.y,
                                a.box.lo.z + (k + 0.5) * d.z);
                sp.inertia_kgm2 = Mat3::zero();
                sp.volume_m3 = parent.volume_m3 * w;
                specs.push_back(sp);
            }
    const double radius = std::cbrt(3.0 * (parent.volume_m3 * w) / (4.0 * kPi));
    const double Iiso = 0.4 * (w * parent.mass_kg) * radius * radius;
    // For a rotating box the point-mass grid underestimates I; the child sphere
    // inertia is chosen so the total split inertia matches the parent inertia
    // only in the isotropic case; generally the grid quadrature determines I.
    // To stay conservative we keep Iiso = 0 (point masses): the KE of the grid
    // is then the orbital KE of the sampled points; the mismatch is explicit.
    (void)Iiso;
    const Result sr = split_state(parent, specs, pol, rel_tol);
    r.out = sr.out;
    r.code = sr.code;
    r.detail = sr.detail;
    r.led = sr.led;
    r.e_after = sr.e_after;
    r.ke_after = sr.ke_after;
    return r;
}

// ------------------------------------------------------------------ repeat journal

// Small bounded idempotency journal: key = (id, generation, seq).  A repeated
// request with the same payload hash returns the stored code and is NOT applied
// again; a different payload under the same seq is a conflict; a seq <= floor
// (evicted source) is too_old; seq 0 is invalid.
class RepeatLog {
public:
    enum class Lookup { fresh, replay, conflict, too_old, invalid_seq };

    struct Stored { uint64_t hash = 0; Code code = Code::ok; };

    explicit RepeatLog(uint64_t window = 1024, uint64_t max_sources = 256, uint64_t floors_cap = 4096)
        : window_(window ? window : 1), max_sources_(max_sources ? max_sources : 1),
          floors_cap_(floors_cap ? floors_cap : 1) {}

    Lookup check(uint64_t id, uint64_t gen, uint64_t seq, uint64_t payload_hash, Code* stored = nullptr) const {
        if (seq == 0) return Lookup::invalid_seq;
        const auto key = std::make_pair(id, gen);
        auto fl = floor_.find(key);
        if (fl != floor_.end() && seq <= fl->second) return Lookup::too_old;
        auto s = src_.find(key);
        if (s == src_.end()) return saturated_ ? Lookup::too_old : Lookup::fresh;
        const Src& st = s->second;
        if (seq > st.hwm) return Lookup::fresh;
        if (st.hwm >= window_ && seq <= st.hwm - window_) return Lookup::too_old;
        auto it = st.win.find(seq);
        if (it == st.win.end()) return Lookup::fresh;
        if (it->second.hash == payload_hash) { if (stored) *stored = it->second.code; return Lookup::replay; }
        return Lookup::conflict;
    }

    bool can_record(uint64_t id, uint64_t gen) const {
        const auto key = std::make_pair(id, gen);
        if (src_.count(key)) return true;
        if (saturated_) return false;
        if (src_.size() < max_sources_) return true;
        if (floor_.size() < floors_cap_) return true;
        for (const auto& kv : src_) if (!floor_.count(kv.first)) return true;
        return false;
    }

    Code record(uint64_t id, uint64_t gen, uint64_t seq, uint64_t payload_hash, Code code) {
        if (seq == 0) return Code::invalid_seq;
        const auto key = std::make_pair(id, gen);
        auto fl = floor_.find(key);
        if (fl != floor_.end() && seq <= fl->second) return Code::too_old;
        auto s = src_.find(key);
        if (s == src_.end()) {
            if (saturated_) return Code::too_old;
            if (src_.size() >= max_sources_) {
                evict_lru();
                if (saturated_) return Code::too_old;
            }
            s = src_.emplace(key, Src{}).first;
        }
        Src& st = s->second;
        if (seq > st.hwm) st.hwm = seq;
        const uint64_t lo = (st.hwm > window_) ? st.hwm - window_ : 0;
        while (!st.win.empty() && st.win.begin()->first <= lo) st.win.erase(st.win.begin());
        st.win[seq] = Stored{payload_hash, code};
        return Code::ok;
    }

    size_t entries() const { size_t n = 0; for (const auto& kv : src_) n += kv.second.win.size(); return n; }
    size_t sources() const { return src_.size(); }
    size_t floors() const { return floor_.size(); }
    bool saturated() const { return saturated_; }
    uint64_t window() const { return window_; }
    uint64_t max_sources() const { return max_sources_; }
    uint64_t floors_cap() const { return floors_cap_; }

private:
    struct Src {
        uint64_t hwm = 0;
        uint64_t last = 0;
        std::map<uint64_t, Stored> win;
    };
    void evict_lru() {
        if (src_.empty()) return;
        auto victim = src_.begin();
        for (auto it = src_.begin(); it != src_.end(); ++it)
            if (it->second.last < victim->second.last) victim = it;
        const uint64_t h = victim->second.hwm;
        const auto key = victim->first;
        src_.erase(victim);
        if (h > 0) {
            auto fl = floor_.find(key);
            if (fl == floor_.end() && floor_.size() >= floors_cap_) {
                saturated_ = true;
                floor_.clear();
            } else if (fl == floor_.end() || fl->second < h) {
                floor_[key] = h;
            }
        }
    }
    uint64_t window_ = 1024, max_sources_ = 256, floors_cap_ = 4096;
    bool saturated_ = false;
    std::map<std::pair<uint64_t, uint64_t>, Src> src_;
    std::map<std::pair<uint64_t, uint64_t>, uint64_t> floor_;
};

}  // namespace mt
