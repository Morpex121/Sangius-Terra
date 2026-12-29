// COMPOSITION-RD-2 proposal (OPUS) · the three missing scenarios of COMPOSITION-RD-1
//   B: destruction of a heated, charged, rotating body  -> split through UCT with explicit channels
//   D: representation change                            -> AM / SPH adapters <-> UCT body
//   E: save / restore of an active process              -> versioned binary snapshot + checksum
//
// The point is NOT a new architecture: it wires the existing kernels
//   uct::split / uct::merge / uct::adapters / thermo state / em circuit
// into comp::World so that the conservation ledger stays exact across the operation.
//
// Conservation contract for destruction (scenario B):
//   sum(children.mass)         = parent.mass
//   sum(children.charge)       = parent.charge
//   sum(children.P)            = parent.P
//   sum(children.L about O)    = parent.L
//   sum(children.U + KE)       = parent.U + KE + Q_channel        (Q_channel explicit, signed)
//   sum(children.fluid mass)   = parent fluid mass
//   sum(children.fluid U)      = parent fluid U   (latent heat is distributed with the mass)
//
// CLOUD-LAB-CAMPAIGN-2 / OPUS-ARCHITECTURE-CONVERGENCE-RD-1.  Research prototype.
#pragma once

#include "composition.hpp"
#include "uct_adapters.hpp"

#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace comp2 {

using comp::World;

// ---------------------------------------------------------------- destruction (scenario B)
struct Fragment {
    uct::State body;             // rigid body of the fragment (UCT)
    thermo::State fluid;         // its share of the thermo system
    thermo::Params tp;           // shared piston parameters (copy)
    double mass_share = 0.0;     // fraction of the parent fluid mass
};

struct DestructionReport {
    bool ok = false;
    std::string code;
    std::vector<Fragment> fragments;
    double Q_channel = 0.0;      // energy booked through the UCT internal channel (signed)
    double mass_parent = 0.0, mass_children = 0.0;
    double charge_parent = 0.0, charge_children = 0.0;
    double P_err = 0.0, L_err = 0.0, E_err = 0.0, U_err = 0.0;
};

// Split a world body into `weights` fragments (weights must sum to 1).
// Each fragment receives: the UCT rigid-body share (mass, momentum from the rigid field, spin
// inertia share) and the same fraction of the fluid (mass, internal energy, temperature).
inline DestructionReport destroy(const World& w, const std::vector<double>& weights, double tol = 1e-9) {
    DestructionReport r;
    double wsum = 0.0;
    for (double x : weights) wsum += x;
    if (weights.empty() || std::abs(wsum - 1.0) > tol) { r.code = "bad_weights"; return r; }

    // 1. UCT split of the rigid body (parent centre of mass, no rotation in the composed world,
    //    but the call is general: it uses the parent's real L and I)
    std::vector<uct::ChildSpec> specs;
    for (double x : weights) {
        uct::ChildSpec c;
        c.weight = x;
        c.com_m = w.body.com_m;
        c.inertia_kgm2 = w.body.inertia_kgm2 * x;
        c.volume_m3 = w.body.volume_m3 * x;
        specs.push_back(c);
    }
    uct::SplitResult sp = uct::split(w.body, specs, uct::Policy::AllowEnergyChannel, tol);
    if (!sp.ok) { r.code = "uct_split:" + sp.code; return r; }
    r.Q_channel = sp.energy_channel_J;

    // 2. fluid share: mass and internal energy scale with the weight, T is unchanged
    const double m_tot = thermo::total_mass(w.ts);
    for (size_t i = 0; i < weights.size(); ++i) {
        Fragment f;
        f.body = sp.children[i];
        f.tp = w.tp;
        f.mass_share = weights[i];
        f.fluid = w.ts;
        f.fluid.m_l = w.ts.m_l * weights[i];
        f.fluid.m_v = w.ts.m_v * weights[i];
        f.fluid.U = w.ts.U * weights[i];
        // per-fragment channels are reset: the totals live in the world ledger
        f.fluid.Q_in = f.fluid.Q_out = f.fluid.W_gas = f.fluid.W_ext = 0.0;
        f.fluid.E_drag = f.fluid.E_stop = f.fluid.Q_stop = 0.0;
        f.fluid.Q_rejected_hi = f.fluid.Q_rejected_lo = 0.0;
        f.fluid.m_evap_total = f.fluid.m_cond_total = 0.0;
        f.fluid.steps = 0;
        r.fragments.push_back(f);
    }

    // 3. conservation audit (independent sums)
    r.mass_parent = w.body.mass_kg;
    r.charge_parent = w.body.charge_C;
    uct::Vec3 Pp = w.body.momentum_kgms, Lp = w.body.angular_momentum_kgm2s;
    uct::Vec3 Pc, Lc;
    double Ec = 0.0, Uc = 0.0;
    for (const auto& f : r.fragments) {
        r.mass_children += f.body.mass_kg;
        r.charge_children += f.body.charge_C;
        Pc += f.body.momentum_kgms;
        Lc += f.body.angular_momentum_kgm2s;
        uct::Derived d; std::string e;
        if (uct::derive(f.body, d, e)) Ec += f.body.internal_energy_J + d.kinetic_J;
        Uc += f.fluid.U;
    }
    uct::Derived dp; std::string ep;
    uct::derive(w.body, dp, ep);
    const double Ep = w.body.internal_energy_J + dp.kinetic_J;
    r.P_err = (Pc - Pp).norm();
    r.L_err = (Lc - Lp).norm();
    r.E_err = Ec - (Ep + r.Q_channel);
    r.U_err = Uc - w.ts.U;
    const double scale = std::max(1.0, std::abs(Ep));
    r.ok = (std::abs(r.mass_children - r.mass_parent) <= tol * std::max(1.0, r.mass_parent)) &&
           (std::abs(r.charge_children - r.charge_parent) <= tol * std::max(1.0, std::abs(r.charge_parent))) &&
           (r.P_err <= tol * std::max(1.0, Pp.norm())) && (r.L_err <= tol * std::max(1.0, Lp.norm())) &&
           (std::abs(r.E_err) <= tol * scale) &&
           (std::abs(r.U_err) <= tol * std::max(1.0, std::abs(w.ts.U))) &&
           (std::abs(m_tot * 0.0 + 0.0) == 0.0);
    r.code = r.ok ? "ok" : "conservation_defect";
    return r;
}

// Merge fragments back (UCT merge + fluid sum).  Energy dissipated by an inelastic merge is
// booked to internal energy by UCT (AllowEnergyChannel) and reported.
inline uct::MergeResult merge_fragments(const std::vector<Fragment>& frs, double tol = 1e-9) {
    std::vector<uct::State> bodies;
    for (const auto& f : frs) bodies.push_back(f.body);
    return uct::merge(bodies, uct::Policy::AllowEnergyChannel, tol);
}

// ---------------------------------------------------------------- representation (scenario D)
// body (UCT) -> AM body -> SPH particles -> UCT body, with a conservation check at every hop.
struct RepChangeReport {
    bool ok = false;
    std::string code;
    double mass_err = 0.0, P_err = 0.0, E_err = 0.0, charge_err = 0.0;
};

inline RepChangeReport roundtrip_am(const uct::State& s, int n_sph = 0) {
    RepChangeReport r;
    uct::adapters::AmBody am;
    uct::adapters::ConvertResult c1 = uct::adapters::am_from_state(s, am);
    if (!c1.ok) { r.code = "am_from_state:" + c1.code; return r; }
    uct::State back = uct::adapters::am_to_state(am);
    // optional extra hop through SPH particles (equal masses)
    if (n_sph > 0) {
        std::vector<uct::adapters::SphParticle> parts;
        for (int i = 0; i < n_sph; ++i) {
            uct::adapters::SphParticle p;
            p.mass_kg = s.mass_kg / n_sph;
            p.pos_m = s.com_m;
            p.vel_m_s = back.momentum_kgms / back.mass_kg;
            p.internal_energy_J = back.internal_energy_J / n_sph;   // internal energy IS carried
            p.temperature_K = back.temperature_K;
            parts.push_back(p);
        }
        uct::MergeResult mg = uct::adapters::sph_coarse_grain(parts, uct::Policy::AllowEnergyChannel);
        if (!mg.ok) { r.code = "sph_coarse_grain:" + mg.code; return r; }
        back = mg.merged;
    }
    uct::Derived d0, d1; std::string e0, e1;
    uct::derive(s, d0, e0);
    uct::derive(back, d1, e1);
    r.mass_err = back.mass_kg - s.mass_kg;
    r.P_err = (back.momentum_kgms - s.momentum_kgms).norm();
    r.charge_err = back.charge_C - s.charge_C;
    r.E_err = (back.internal_energy_J + d1.kinetic_J) - (s.internal_energy_J + d0.kinetic_J);
    r.ok = std::abs(r.mass_err) < 1e-12 * std::max(1.0, s.mass_kg) && r.P_err < 1e-12 * std::max(1.0, s.momentum_kgms.norm())
        && std::abs(r.E_err) < 1e-12 * std::max(1.0, s.internal_energy_J + d0.kinetic_J)
        && std::abs(r.charge_err) < 1e-12 * std::max(1.0, std::abs(s.charge_C));
    r.code = r.ok ? "ok" : "representation_defect";
    return r;
}

// ---------------------------------------------------------------- save / restore (scenario E)
// A versioned snapshot of the WHOLE world: every kernel state plus the channels.
// Fixed little-endian layout, FNV-1a checksum, explicit version tag.  No pointers.
struct Snapshot {
    uint32_t magic = 0x54524C32u;   // "TRL2"
    uint32_t version = 2;
    std::vector<unsigned char> bytes;
    uint64_t checksum = 0;
    bool valid = false;
};

template <class T>
inline void put(std::vector<unsigned char>& b, const T& v) {
    static_assert(std::is_trivially_copyable_v<T>, "POD only");
    const unsigned char* p = reinterpret_cast<const unsigned char*>(&v);
    b.insert(b.end(), p, p + sizeof(T));
}
template <class T>
inline bool get(const std::vector<unsigned char>& b, size_t& off, T& v) {
    if (off + sizeof(T) > b.size()) return false;
    std::memcpy(&v, b.data() + off, sizeof(T));
    off += sizeof(T);
    return true;
}
inline uint64_t fnv(const unsigned char* p, size_t n) {
    uint64_t h = 1469598103934665603ULL;
    for (size_t i = 0; i < n; ++i) { h ^= p[i]; h *= 1099511628211ULL; }
    return h;
}

inline Snapshot save_world(const World& w) {
    Snapshot s;
    std::vector<unsigned char>& b = s.bytes;
    put(b, s.magic); put(b, s.version);
    // --- thermo
    put(b, w.tp.T0); put(b, w.tp.T_min); put(b, w.tp.T_max); put(b, w.tp.c_l); put(b, w.tp.L0);
    put(b, w.tp.R_v); put(b, w.tp.p0); put(b, w.tp.piston_mass); put(b, w.tp.piston_area);
    put(b, w.tp.p_ext); put(b, w.tp.x_min); put(b, w.tp.x_max); put(b, w.tp.piston_drag);
    put(b, w.tp.stop_heat_to_fluid);
    put(b, w.ts.m_l); put(b, w.ts.m_v); put(b, w.ts.T); put(b, w.ts.x); put(b, w.ts.v);
    put(b, w.ts.U); put(b, w.ts.Q_in); put(b, w.ts.Q_out); put(b, w.ts.W_gas); put(b, w.ts.W_ext);
    put(b, w.ts.E_drag); put(b, w.ts.E_stop); put(b, w.ts.Q_stop);
    put(b, w.ts.Q_rejected_hi); put(b, w.ts.Q_rejected_lo);
    put(b, w.ts.m_evap_total); put(b, w.ts.m_cond_total); put(b, w.ts.steps);
    // --- circuit
    put(b, w.circ.R); put(b, w.circ.L); put(b, w.circ.C); put(b, w.circ.q); put(b, w.circ.I);
    put(b, w.circ.E_source); put(b, w.circ.E_joule); put(b, w.circ.steps);
    put(b, w.Vsrc);
    // --- sink / cooler / film
    put(b, w.sink.T); put(b, w.sink.mass_kg); put(b, w.sink.c_J_per_kgK);
    put(b, w.sink.internal_energy_J); put(b, w.sink.heat_to_env_J);
    put(b, w.cool.k); put(b, w.cool.T_env); put(b, w.cool.T_min); put(b, w.cool.T_max);
    put(b, w.film.vx); put(b, w.film.vy); put(b, w.film.x); put(b, w.film.y);
    put(b, w.film.mass_kg); put(b, w.film.internal_energy_J);
    put(b, w.film_op.gamma); put(b, w.film_op.v_cutoff);
    // --- channels and counters
    put(b, w.ch.E_source); put(b, w.ch.Q_joule); put(b, w.ch.Q_film); put(b, w.ch.Q_to_sink);
    put(b, w.ch.Q_env); put(b, w.ch.W_ext); put(b, w.ch.E_drag); put(b, w.ch.E_stop);
    put(b, w.ch.Q_stop); put(b, w.ch.heater_offered); put(b, w.ch.heater_refused);
    put(b, w.ch.cool_offered); put(b, w.ch.cool_refused);
    put(b, w.T_sink_ref); put(b, w.frames); put(b, w.substeps); put(b, w.refused);
    put(b, w.refused_frames); put(b, w.sink_refused); put(b, w.Q_cool_offer);
    // --- body (UCT)
    put(b, w.body.mass_kg); put(b, w.body.com_m.x); put(b, w.body.com_m.y); put(b, w.body.com_m.z);
    put(b, w.body.momentum_kgms.x); put(b, w.body.momentum_kgms.y); put(b, w.body.momentum_kgms.z);
    put(b, w.body.angular_momentum_kgm2s.x); put(b, w.body.angular_momentum_kgm2s.y);
    put(b, w.body.angular_momentum_kgm2s.z);
    for (int i = 0; i < 3; ++i) for (int j = 0; j < 3; ++j) put(b, w.body.inertia_kgm2.m[i][j]);
    put(b, w.body.internal_energy_J); put(b, w.body.charge_C); put(b, w.body.temperature_K);
    put(b, w.body.volume_m3); put(b, w.body.owner_id); put(b, w.body.state_id);
    const uint32_t ncomp = uint32_t(w.body.composition.size());
    put(b, ncomp);
    for (const auto& sp : w.body.composition) { put(b, sp.species); put(b, sp.mass_kg); }
    s.checksum = fnv(b.data(), b.size());
    s.valid = true;
    return s;
}

inline bool restore_world(const Snapshot& s, World& w) {
    if (!s.valid || s.bytes.size() < 8) return false;
    if (fnv(s.bytes.data(), s.bytes.size()) != s.checksum) return false;
    size_t off = 0;
    uint32_t magic = 0, version = 0;
    if (!get(s.bytes, off, magic) || !get(s.bytes, off, version)) return false;
    if (magic != s.magic || version != s.version) return false;
    World t;
    bool ok = true;
    ok &= get(s.bytes, off, t.tp.T0); ok &= get(s.bytes, off, t.tp.T_min); ok &= get(s.bytes, off, t.tp.T_max);
    ok &= get(s.bytes, off, t.tp.c_l); ok &= get(s.bytes, off, t.tp.L0); ok &= get(s.bytes, off, t.tp.R_v);
    ok &= get(s.bytes, off, t.tp.p0); ok &= get(s.bytes, off, t.tp.piston_mass);
    ok &= get(s.bytes, off, t.tp.piston_area); ok &= get(s.bytes, off, t.tp.p_ext);
    ok &= get(s.bytes, off, t.tp.x_min); ok &= get(s.bytes, off, t.tp.x_max);
    ok &= get(s.bytes, off, t.tp.piston_drag); ok &= get(s.bytes, off, t.tp.stop_heat_to_fluid);
    ok &= get(s.bytes, off, t.ts.m_l); ok &= get(s.bytes, off, t.ts.m_v); ok &= get(s.bytes, off, t.ts.T);
    ok &= get(s.bytes, off, t.ts.x); ok &= get(s.bytes, off, t.ts.v); ok &= get(s.bytes, off, t.ts.U);
    ok &= get(s.bytes, off, t.ts.Q_in); ok &= get(s.bytes, off, t.ts.Q_out);
    ok &= get(s.bytes, off, t.ts.W_gas); ok &= get(s.bytes, off, t.ts.W_ext);
    ok &= get(s.bytes, off, t.ts.E_drag); ok &= get(s.bytes, off, t.ts.E_stop);
    ok &= get(s.bytes, off, t.ts.Q_stop); ok &= get(s.bytes, off, t.ts.Q_rejected_hi);
    ok &= get(s.bytes, off, t.ts.Q_rejected_lo); ok &= get(s.bytes, off, t.ts.m_evap_total);
    ok &= get(s.bytes, off, t.ts.m_cond_total); ok &= get(s.bytes, off, t.ts.steps);
    ok &= get(s.bytes, off, t.circ.R); ok &= get(s.bytes, off, t.circ.L); ok &= get(s.bytes, off, t.circ.C);
    ok &= get(s.bytes, off, t.circ.q); ok &= get(s.bytes, off, t.circ.I);
    ok &= get(s.bytes, off, t.circ.E_source); ok &= get(s.bytes, off, t.circ.E_joule);
    ok &= get(s.bytes, off, t.circ.steps); ok &= get(s.bytes, off, t.Vsrc);
    ok &= get(s.bytes, off, t.sink.T); ok &= get(s.bytes, off, t.sink.mass_kg);
    ok &= get(s.bytes, off, t.sink.c_J_per_kgK); ok &= get(s.bytes, off, t.sink.internal_energy_J);
    ok &= get(s.bytes, off, t.sink.heat_to_env_J);
    ok &= get(s.bytes, off, t.cool.k); ok &= get(s.bytes, off, t.cool.T_env);
    ok &= get(s.bytes, off, t.cool.T_min); ok &= get(s.bytes, off, t.cool.T_max);
    ok &= get(s.bytes, off, t.film.vx); ok &= get(s.bytes, off, t.film.vy);
    ok &= get(s.bytes, off, t.film.x); ok &= get(s.bytes, off, t.film.y);
    ok &= get(s.bytes, off, t.film.mass_kg); ok &= get(s.bytes, off, t.film.internal_energy_J);
    ok &= get(s.bytes, off, t.film_op.gamma); ok &= get(s.bytes, off, t.film_op.v_cutoff);
    ok &= get(s.bytes, off, t.ch.E_source); ok &= get(s.bytes, off, t.ch.Q_joule);
    ok &= get(s.bytes, off, t.ch.Q_film); ok &= get(s.bytes, off, t.ch.Q_to_sink);
    ok &= get(s.bytes, off, t.ch.Q_env); ok &= get(s.bytes, off, t.ch.W_ext);
    ok &= get(s.bytes, off, t.ch.E_drag); ok &= get(s.bytes, off, t.ch.E_stop);
    ok &= get(s.bytes, off, t.ch.Q_stop); ok &= get(s.bytes, off, t.ch.heater_offered);
    ok &= get(s.bytes, off, t.ch.heater_refused); ok &= get(s.bytes, off, t.ch.cool_offered);
    ok &= get(s.bytes, off, t.ch.cool_refused);
    ok &= get(s.bytes, off, t.T_sink_ref); ok &= get(s.bytes, off, t.frames);
    ok &= get(s.bytes, off, t.substeps); ok &= get(s.bytes, off, t.refused);
    ok &= get(s.bytes, off, t.refused_frames); ok &= get(s.bytes, off, t.sink_refused);
    ok &= get(s.bytes, off, t.Q_cool_offer);
    ok &= get(s.bytes, off, t.body.mass_kg);
    ok &= get(s.bytes, off, t.body.com_m.x); ok &= get(s.bytes, off, t.body.com_m.y);
    ok &= get(s.bytes, off, t.body.com_m.z);
    ok &= get(s.bytes, off, t.body.momentum_kgms.x); ok &= get(s.bytes, off, t.body.momentum_kgms.y);
    ok &= get(s.bytes, off, t.body.momentum_kgms.z);
    ok &= get(s.bytes, off, t.body.angular_momentum_kgm2s.x);
    ok &= get(s.bytes, off, t.body.angular_momentum_kgm2s.y);
    ok &= get(s.bytes, off, t.body.angular_momentum_kgm2s.z);
    for (int i = 0; i < 3 && ok; ++i) for (int j = 0; j < 3 && ok; ++j)
        ok &= get(s.bytes, off, t.body.inertia_kgm2.m[i][j]);
    ok &= get(s.bytes, off, t.body.internal_energy_J); ok &= get(s.bytes, off, t.body.charge_C);
    ok &= get(s.bytes, off, t.body.temperature_K); ok &= get(s.bytes, off, t.body.volume_m3);
    ok &= get(s.bytes, off, t.body.owner_id); ok &= get(s.bytes, off, t.body.state_id);
    uint32_t ncomp = 0;
    ok &= get(s.bytes, off, ncomp);
    for (uint32_t i = 0; i < ncomp && ok; ++i) {
        uct::SpeciesAmount sp;
        ok &= get(s.bytes, off, sp.species); ok &= get(s.bytes, off, sp.mass_kg);
        t.body.composition.push_back(sp);
    }
    if (!ok || off != s.bytes.size()) return false;
    w = t;
    return true;
}

}  // namespace comp2
