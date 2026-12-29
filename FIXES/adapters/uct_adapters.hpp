// UCT-CORE · integration adapters (contracts only — production is NOT modified)
//
// Each adapter maps an existing system's state to/from uct::State and declares which
// transfer operations it supports.  The adapters are header-only, dependency-free and
// deliberately thin: they are the contract that a production integration must satisfy.
//
//   AM      — Adaptive Matter (bodies / cells of matter)
//   SMS     — structural material state (rigid bodies, fracture)
//   WMS     — world mass system (global mass budget / ownership)
//   SPH     — fluid particles (sphport::FParticle-like)
//   PHASE   — phase transitions (liquid <-> gas <-> solid)
//   FRACTURE— FractureGC (planar cut into halves)
//
// A system adapter must provide:
//   to_state(system_body)  -> uct::State      (all extensive quantities, explicit)
//   from_state(state, out) -> bool            (writes back atomically, validates)
//   supports(op)           -> bool            (which operations are meaningful)
// If a quantity is not tracked by the system, the adapter MUST report it as zero and
// the caller must not assume conservation for it (see CONTRACT.md §3).

#pragma once

#include "uct.hpp"

namespace uct {
namespace adapters {

enum class Op : uint32_t { Split = 1, Merge = 2, LOD = 4, OwnerTransfer = 8, Exchange = 16, PhaseChange = 32 };

// Result of a conversion: ok=false must leave the target untouched.
struct ConvertResult {
    bool ok = false;
    std::string code;
};

// ---------------------------------------------------------------- AM
struct AmBody {
    double mass_kg = 0.0;
    Vec3 com_m;
    Vec3 velocity_m_s;
    Vec3 omega_rad_s;
    Mat3 inertia_kgm2;
    double internal_energy_J = 0.0;
    double charge_C = 0.0;
    double temperature_K = 293.15;
    double volume_m3 = 0.0;
    uint64_t id = 0;
};

inline State am_to_state(const AmBody& b) {
    State s;
    s.mass_kg = b.mass_kg;
    s.com_m = b.com_m;
    s.momentum_kgms = b.velocity_m_s * b.mass_kg;
    s.inertia_kgm2 = b.inertia_kgm2;
    s.angular_momentum_kgm2s = s.com_m.cross(s.momentum_kgms) + s.inertia_kgm2 * b.omega_rad_s;
    s.internal_energy_J = b.internal_energy_J;
    s.charge_C = b.charge_C;
    s.temperature_K = b.temperature_K;
    s.volume_m3 = b.volume_m3;
    s.owner_id = b.id;
    s.state_id = b.id;
    return s;
}

inline ConvertResult am_from_state(const State& s, AmBody& out) {
    ConvertResult r;
    const std::string e = validate(s);
    if (!e.empty()) { r.code = "invalid:" + e; return r; }
    Derived d; std::string de;
    if (!derive(s, d, de)) { r.code = "derive:" + de; return r; }
    AmBody b;
    b.mass_kg = s.mass_kg;
    b.com_m = s.com_m;
    b.velocity_m_s = d.velocity_m_s;
    b.omega_rad_s = d.omega_rad_s;
    b.inertia_kgm2 = s.inertia_kgm2;
    b.internal_energy_J = s.internal_energy_J;
    b.charge_C = s.charge_C;
    b.temperature_K = s.temperature_K;
    b.volume_m3 = s.volume_m3;
    b.id = s.owner_id;
    out = b;
    r.ok = true;
    r.code = "ok";
    return r;
}

// ---------------------------------------------------------------- SMS (structural)
// SMS stores a rigid body as (mass, inertia, pose, velocity, omega).  Charge and
// composition may be absent: they are reported as zero, and conservation of charge is
// only claimed if `has_charge` is true.
struct SmsBody {
    double mass_kg = 0.0;
    Vec3 com_m;
    Vec3 velocity_m_s;
    Vec3 omega_rad_s;
    Mat3 inertia_kgm2;
    double internal_energy_J = 0.0;
    double charge_C = 0.0;
    bool has_charge = false;
};

inline State sms_to_state(const SmsBody& b) {
    State s;
    s.mass_kg = b.mass_kg;
    s.com_m = b.com_m;
    s.momentum_kgms = b.velocity_m_s * b.mass_kg;
    s.inertia_kgm2 = b.inertia_kgm2;
    s.angular_momentum_kgm2s = s.com_m.cross(s.momentum_kgms) + s.inertia_kgm2 * b.omega_rad_s;
    s.internal_energy_J = b.internal_energy_J;
    s.charge_C = b.has_charge ? b.charge_C : 0.0;
    return s;
}

// ---------------------------------------------------------------- WMS (world mass system)
// WMS holds the global ownership ledger: (owner id, mass).  A transfer between owners is
// a split (mass leaves one owner) + merge (mass arrives at another) — never a copy.
struct WmsEntry {
    uint64_t owner = 0;
    double mass_kg = 0.0;
};

inline SplitResult wms_split_off(State& owner_state, double mass_kg, Vec3 com, Mat3 inertia,
                                 uint64_t new_owner) {
    SplitResult r;
    if (!(mass_kg > 0.0) || mass_kg > owner_state.mass_kg) { r.code = "wms_mass_out_of_range"; return r; }
    const double w = mass_kg / owner_state.mass_kg;
    if (!(w > 0.0) || w >= 1.0) { r.code = "wms_weight_out_of_range"; return r; }
    // the remaining part stays with the original owner; the split-off part goes to new_owner
    std::vector<ChildSpec> specs(2);
    specs[0].weight = 1.0 - w;
    // the remainder's centre is chosen so that the mass-weighted mean equals the parent com
    specs[0].com_m = (owner_state.com_m - com * w) / (1.0 - w);
    specs[0].inertia_kgm2 = owner_state.inertia_kgm2 * (1.0 - w);  // geometric estimate, see note
    specs[1].weight = w;
    specs[1].com_m = com;
    specs[1].inertia_kgm2 = inertia;
    return split(owner_state, specs, Policy::AllowEnergyChannel, 1e-9);
}

// ---------------------------------------------------------------- SPH
// SPH particles carry mass, position, velocity and a scalar internal energy.  They have
// no inertia, no charge and no composition: the adapter reports those as zero/absent.
struct SphParticle {
    double mass_kg = 0.0;
    Vec3 pos_m;
    Vec3 vel_m_s;
    double internal_energy_J = 0.0;
    double temperature_K = 293.15;
};

inline State sph_to_state(const SphParticle& p) {
    State s;
    s.mass_kg = p.mass_kg;
    s.com_m = p.pos_m;
    s.momentum_kgms = p.vel_m_s * p.mass_kg;
    s.inertia_kgm2 = Mat3::zero();
    s.angular_momentum_kgm2s = s.com_m.cross(s.momentum_kgms);  // spin is zero: point particle
    s.internal_energy_J = p.internal_energy_J;
    s.temperature_K = p.temperature_K;
    return s;
}

// Merge a set of SPH grains into one holder (coarse-graining).  Because grains are
// point-like, the merge dissipates the relative kinetic energy into internal energy.
inline MergeResult sph_coarse_grain(const std::vector<SphParticle>& grains, Policy policy = Policy::AllowEnergyChannel) {
    std::vector<State> states;
    states.reserve(grains.size());
    for (const auto& g : grains) states.push_back(sph_to_state(g));
    return merge(states, policy);
}

// ---------------------------------------------------------------- PHASE
// Phase change transfers a mass fraction from one phase holder to another.  The latent
// heat is an EXPLICIT exchange: it must come from the internal energy of the donor or
// from the environment (Exchange with internal_energy_J != 0).  This adapter only checks
// the mass/energy bookkeeping; the latent-heat value comes from the material catalogue.
struct PhaseChangeRequest {
    double mass_kg = 0.0;            // mass to transfer
    double latent_heat_J_per_kg = 0.0;
    bool heat_from_donor = true;     // true: donor internal energy pays; false: environment exchange
};

inline SplitResult phase_change(State& donor, State& receiver, const PhaseChangeRequest& req,
                                Ledger& ledger, std::string& code) {
    SplitResult r;
    if (!(req.mass_kg > 0.0) || req.mass_kg > donor.mass_kg) { r.code = "phase_mass_out_of_range"; return r; }
    const double w = req.mass_kg / donor.mass_kg;
    if (!(w > 0.0) || w >= 1.0) { r.code = "phase_weight_out_of_range"; return r; }
    std::vector<ChildSpec> specs(2);
    specs[0].weight = 1.0 - w;
    specs[0].com_m = (donor.com_m - receiver.com_m * w) / (1.0 - w);
    specs[0].inertia_kgm2 = donor.inertia_kgm2 * (1.0 - w);
    specs[1].weight = w;
    specs[1].com_m = receiver.com_m;
    specs[1].inertia_kgm2 = receiver.inertia_kgm2 * w;
    SplitResult sp = split(donor, specs, Policy::AllowEnergyChannel, 1e-9);
    if (!sp.ok) { r.code = "phase_split:" + sp.code; return r; }
    State moved = sp.children[1];
    const double heat = req.mass_kg * req.latent_heat_J_per_kg;
    // the latent heat is STORED in the new phase (internal energy), not destroyed
    if (req.heat_from_donor) {
        if (sp.children[0].internal_energy_J < heat) { r.code = "phase_latent_heat_unavailable"; return r; }
        sp.children[0].internal_energy_J -= heat;
        moved.internal_energy_J += heat;
    } else {
        Exchange ex;
        ex.internal_energy_J = heat;
        std::string ec;
        if (!apply_exchange(moved, ex, ledger, ec)) { r.code = "phase_env_exchange:" + ec; return r; }
    }
    // merge the moved part into the receiver (atomic)
    std::vector<State> dst{receiver, moved};
    MergeResult mg = merge(dst, Policy::AllowEnergyChannel, 1e-9);
    if (!mg.ok) { r.code = "phase_merge:" + mg.code; return r; }
    donor = sp.children[0];
    receiver = mg.merged;
    code = "ok";
    r.ok = true;
    r.code = "ok";
    r.children = sp.children;
    return r;
}

// ---------------------------------------------------------------- FRACTURE (FractureGC)
// The production FractureGC defect (Qwen D-001) assigned the FULL parent charge to every
// half.  The contract below is the corrected form: every extensive quantity is weighted.
struct FractureHalf {
    double weight = 0.0;
    Vec3 com_m;
    Mat3 inertia_kgm2;
};

inline SplitResult fracture_planar(const State& parent, const std::vector<FractureHalf>& halves, Policy policy) {
    std::vector<ChildSpec> specs;
    specs.reserve(halves.size());
    for (const auto& h : halves) {
        ChildSpec c;
        c.weight = h.weight;
        c.com_m = h.com_m;
        c.inertia_kgm2 = h.inertia_kgm2;
        specs.push_back(c);
    }
    return split(parent, specs, policy, 1e-9);
}

// Contract check used by all adapters: a transfer result is accepted only if the audit
// passes within tolerance OR every channel is explicitly recorded.
inline bool accept_transfer(const State& parent, const SplitResult& r, double tol = 1e-9) {
    if (!r.ok) return false;
    const Defects d = audit(parent, r.children);
    if (d.mass > tol || d.charge > tol || d.momentum > tol) return false;
    if (d.angular > tol && r.channels.empty()) return false;
    if (d.energy > tol && r.channels.empty()) return false;
    return true;
}

}  // namespace adapters
}  // namespace uct
