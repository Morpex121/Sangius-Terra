// GRAND-CONVERGENCE-RD-1 · gc_core.hpp
//
// Portable (no UE) conservation/transaction layer built ON TOP of the existing
// project headers uct.hpp / thermo_cycle.hpp / em_core.hpp.  It does not replace
// them: it adds what they lack (Gate B):
//   * explicit open-channel ledger separated from the closed-world invariant;
//   * atomic prepare / commit / abort for an exchange between two holders;
//   * idempotency by (holder, seq), retry with a different payload is refused;
//   * revisions / generation ids, stale-revision and owner-disappearance refusal;
//   * overflow / NaN / negative-mass refusal with no partial side effects.
//
// Evidence level: CPU_TESTS_PASS (standalone).  Not integrated in UE.
#pragma once

#include "uct.hpp"

#include <cstdint>
#include <limits>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace gc {

using uct::State;
using uct::Vec3;
using uct::SpeciesAmount;

// ------------------------------------------------------------------ result codes

enum class Code : int {
    ok = 0,
    negative_mass,
    nonfinite,
    unknown_owner,
    owner_dead,
    stale_revision,
    payload_mismatch,          // replay of a (src,seq) with a different payload
    validation_failed,         // uct::validate rejected the resulting state
    overflow,
    composition_mismatch,
    transfer_exceeds_mass,
    gravity_unavailable,
    refused_atomic,
};

inline const char* code_name(Code c) {
    switch (c) {
        case Code::ok: return "ok";
        case Code::negative_mass: return "negative_mass";
        case Code::nonfinite: return "nonfinite";
        case Code::unknown_owner: return "unknown_owner";
        case Code::owner_dead: return "owner_dead";
        case Code::stale_revision: return "stale_revision";
        case Code::payload_mismatch: return "payload_mismatch";
        case Code::validation_failed: return "validation_failed";
        case Code::overflow: return "overflow";
        case Code::composition_mismatch: return "composition_mismatch";
        case Code::transfer_exceeds_mass: return "transfer_exceeds_mass";
        case Code::gravity_unavailable: return "gravity_unavailable";
        case Code::refused_atomic: return "refused_atomic";
    }
    return "?";
}

// ------------------------------------------------------------------ open channels vs closed world
//
// CLOSED-WORLD INVARIANT (no external exchange):
//     E_closed = sum_over_holders( U + KE + PE_gravity )
// must not change under any internal transfer.
//
// OPEN channels (each one is an explicit, named receipt; residual is never
// smuggled into U):
struct Channels {
    double work_ext_J = 0.0;        // external mechanical work done on the world
    double heat_in_J = 0.0;         // heat delivered by a declared source
    double heat_out_J = 0.0;        // heat removed to a declared sink
    double radiation_J = 0.0;       // net radiative exchange with the environment
    double chemical_J = 0.0;        // stored chemical energy change (signed)
    double field_J = 0.0;           // field energy exchange (signed)
    double destruction_J = 0.0;     // fracture / dissipation channel
    double gravity_J = 0.0;         // work done against the gravity field by transfers
    double net_in() const {
        return work_ext_J + heat_in_J - heat_out_J + radiation_J + chemical_J + field_J +
               destruction_J - gravity_J;
    }
};

// ------------------------------------------------------------------ entities

struct Entity {
    uct::State state;
    uint64_t revision = 1;    // bumped by every committed mutation
    uint64_t generation = 0;  // lifetime counter; a re-created owner gets a new one
    uint64_t owner = 0;
    bool alive = true;
};

struct Request {
    uint64_t src = 0;
    uint64_t dst = 0;
    uint64_t seq = 0;                 // caller idempotency key, unique per src
    double mass_kg = 0.0;
    double charge_C = 0.0;
    double internal_energy_J = 0.0;
    uint64_t expect_rev_src = 0;      // 0 = no optimistic check
    uint64_t expect_rev_dst = 0;
    uint64_t expect_gen_dst = 0;
};

struct Prepared {
    bool valid = false;
    Code code = Code::ok;
    uint64_t src = 0, dst = 0, seq = 0;
    uct::State a, b;                  // resulting states (copies)
    uint64_t rev_a = 0, rev_b = 0;
    double mass = 0.0, charge = 0.0, u = 0.0;
    uint64_t payload_hash = 0;
    double gravity_work_J = 0.0;
};

inline uint64_t payload_hash(const Request& r) {
    uint64_t h = 1469598103934665603ULL;
    auto mix = [&](const void* p, size_t n) {
        const unsigned char* q = static_cast<const unsigned char*>(p);
        for (size_t i = 0; i < n; ++i) { h ^= q[i]; h *= 1099511628211ULL; }
    };
    mix(&r.mass_kg, sizeof(r.mass_kg));
    mix(&r.charge_C, sizeof(r.charge_C));
    mix(&r.internal_energy_J, sizeof(r.internal_energy_J));
    mix(&r.dst, sizeof(r.dst));
    return h;
}

// ------------------------------------------------------------------ world

class World {
public:
    bool use_gravity = false;
    double gravity_z = 9.80665;   // positive = pulls toward -z; PE = m g z
    std::map<uint64_t, Entity> entities;
    Channels channels;

    // (src, seq) -> (payload hash, outcome) : the idempotency record
    std::map<std::pair<uint64_t, uint64_t>, std::pair<uint64_t, Code>> seen;

    double internal_energy() const {
        double s = 0.0;
        for (const auto& kv : entities) if (kv.second.alive) s += kv.second.state.internal_energy_J;
        return s;
    }
    double kinetic_energy() const {
        double s = 0.0;
        for (const auto& kv : entities) {
            if (!kv.second.alive) continue;
            const uct::State& st = kv.second.state;
            if (!(st.mass_kg > 0.0)) continue;
            s += 0.5 * st.momentum_kgms.norm2() / st.mass_kg;
        }
        return s;
    }
    double potential_energy() const {
        double s = 0.0;
        for (const auto& kv : entities) {
            if (!kv.second.alive) continue;
            s += kv.second.state.mass_kg * gravity_z * kv.second.state.com_m.z;
        }
        return s;
    }
    double closed_energy() const { return internal_energy() + kinetic_energy() + potential_energy(); }

    // ------------------------------------------------------------------ prepare
    Prepared prepare(const Request& r, double tol = 1e-9) const {
        Prepared p;
        p.src = r.src; p.dst = r.dst; p.seq = r.seq; p.payload_hash = payload_hash(r);
        p.mass = r.mass_kg; p.charge = r.charge_C; p.u = r.internal_energy_J;

        auto is = entities.find(r.src);
        auto id = entities.find(r.dst);
        if (is == entities.end() || id == entities.end()) { p.code = Code::unknown_owner; return p; }
        if (!is->second.alive || !id->second.alive) { p.code = Code::owner_dead; return p; }

        const Entity& S = is->second;
        const Entity& D = id->second;

        if (!std::isfinite(r.mass_kg) || !std::isfinite(r.charge_C) ||
            !std::isfinite(r.internal_energy_J)) { p.code = Code::nonfinite; return p; }
        if (r.mass_kg < 0.0) { p.code = Code::negative_mass; return p; }
        if (r.expect_rev_src != 0 && r.expect_rev_src != S.revision) { p.code = Code::stale_revision; return p; }
        if (r.expect_rev_dst != 0 && r.expect_rev_dst != D.revision) { p.code = Code::stale_revision; return p; }
        if (r.expect_gen_dst != 0 && r.expect_gen_dst != D.generation) { p.code = Code::stale_revision; return p; }
        if (r.mass_kg > S.state.mass_kg) { p.code = Code::transfer_exceeds_mass; return p; }
        // a holder may never be left with zero or negative mass (uct::validate requires > 0)
        if (S.state.mass_kg - r.mass_kg <= 0.0) { p.code = Code::negative_mass; return p; }

        uct::State a = S.state, b = D.state;
        const double f = (S.state.mass_kg > 0.0) ? (r.mass_kg / S.state.mass_kg) : 0.0;

        // species must be tracked on both sides exactly once: composition is extensive
        const auto ts = S.state.tracking(), td = D.state.tracking();
        if (r.mass_kg > 0.0 && (ts != td)) { p.code = Code::composition_mismatch; return p; }

        a.mass_kg -= r.mass_kg;
        b.mass_kg += r.mass_kg;
        a.charge_C -= r.charge_C;
        b.charge_C += r.charge_C;
        a.internal_energy_J -= r.internal_energy_J;
        b.internal_energy_J += r.internal_energy_J;

        if (ts == uct::CompositionMode::Known) {
            for (auto& sp : a.composition) sp.mass_kg *= (1.0 - f);
            for (const auto& sp : S.state.composition) {
                bool found = false;
                for (auto& d : b.composition)
                    if (d.species == sp.species) { d.mass_kg += sp.mass_kg * f; found = true; break; }
                if (!found) b.composition.push_back(SpeciesAmount{sp.species, sp.mass_kg * f});
            }
            std::sort(b.composition.begin(), b.composition.end(),
                      [](const SpeciesAmount& x, const SpeciesAmount& y) { return x.species < y.species; });
        }

        // overflow guard on the arithmetic itself
        if (!std::isfinite(a.mass_kg) || !std::isfinite(b.mass_kg) ||
            !std::isfinite(a.charge_C) || !std::isfinite(b.charge_C) ||
            !std::isfinite(a.internal_energy_J) || !std::isfinite(b.internal_energy_J)) {
            p.code = Code::overflow; return p;
        }
        const std::string ea = uct::validate(a, tol), eb = uct::validate(b, tol);
        if (!ea.empty() || !eb.empty()) { p.code = Code::validation_failed; return p; }

        if (use_gravity && r.mass_kg > 0.0) {
            p.gravity_work_J = r.mass_kg * gravity_z * (b.com_m.z - a.com_m.z);
            // note: a.com_m/b.com_m are not changed by this transfer; the field work of a
            // transfer between holders sitting at different z is accounted explicitly below.
            p.gravity_work_J = r.mass_kg * gravity_z * (D.state.com_m.z - S.state.com_m.z);
        }

        // exact conservation check of the closed pair (before commit)
        const double m0 = S.state.mass_kg + D.state.mass_kg, m1 = a.mass_kg + b.mass_kg;
        const double q0 = S.state.charge_C + D.state.charge_C, q1 = a.charge_C + b.charge_C;
        const double u0 = S.state.internal_energy_J + D.state.internal_energy_J,
                     u1 = a.internal_energy_J + b.internal_energy_J;
        const double ms = std::max({1.0, std::abs(m0), std::abs(m1)});
        const double qs = std::max({1.0, std::abs(q0), std::abs(q1)});
        const double us = std::max({1.0, std::abs(u0), std::abs(u1)});
        if (std::abs(m1 - m0) > tol * ms || std::abs(q1 - q0) > tol * qs || std::abs(u1 - u0) > tol * us) {
            p.code = Code::refused_atomic; return p;
        }

        p.a = std::move(a); p.b = std::move(b);
        p.rev_a = S.revision + 1; p.rev_b = D.revision + 1;
        p.code = Code::ok; p.valid = true;
        return p;
    }

    // ------------------------------------------------------------------ commit
    Code commit(const Prepared& p) {
        if (!p.valid || p.code != Code::ok) return p.code;
        auto is = entities.find(p.src);
        auto id = entities.find(p.dst);
        if (is == entities.end() || id == entities.end()) return Code::unknown_owner;
        if (!is->second.alive || !id->second.alive) return Code::owner_dead;
        // optimistic concurrency: the world may have moved since prepare()
        if (is->second.revision + 1 != p.rev_a || id->second.revision + 1 != p.rev_b)
            return Code::stale_revision;
        is->second.state = p.a; is->second.revision = p.rev_a;
        id->second.state = p.b; id->second.revision = p.rev_b;
        channels.gravity_J += p.gravity_work_J;
        return Code::ok;
    }

    // ------------------------------------------------------------------ transactional apply
    //
    // prepare -> commit in one call; the idempotency record makes a replay with the same
    // payload a no-op and a replay with a different payload an error.
    Code apply(const Request& r, double tol = 1e-9) {
        const auto key = std::make_pair(r.src, r.seq);
        const uint64_t h = payload_hash(r);
        auto it = seen.find(key);
        if (it != seen.end()) {
            if (it->second.first != h) return Code::payload_mismatch;
            if (it->second.second == Code::ok) return Code::ok;  // idempotent replay
            return it->second.second;
        }
        const Prepared p = prepare(r, tol);
        Code c = p.code;
        if (c == Code::ok) c = commit(p);
        seen[key] = {h, c};
        return c;
    }

    void abort(const Prepared&) {}  // no side effects were taken by prepare()

    // ------------------------------------------------------------------ lifetime
    uint64_t create(const uct::State& s, uint64_t owner_id = 0) {
        const uint64_t id = next_id_++;
        Entity e;
        e.state = s; e.owner = owner_id;
        e.generation = ++generation_counter_;
        entities[id] = e;
        return id;
    }
    void retire(uint64_t id) { auto it = entities.find(id); if (it != entities.end()) it->second.alive = false; }

    uint64_t next_id_ = 1;
    uint64_t generation_counter_ = 0;
};

}  // namespace gc
