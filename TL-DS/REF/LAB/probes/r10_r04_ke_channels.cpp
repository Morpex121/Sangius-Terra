// POST-OPUS HAIKU · PROBES/r10_r04_ke_channels.cpp
// R04 (KE ledger) — independent RED->GREEN probe for candidate 0006
// (named mechanical channels on uct::Ledger, no automatic heat).
//
// Facts checked independently of the library's own formulas:
//   * orbital KE = |p|^2 / (2 m); spin KE = 0.5 w . (I w) with I w = L_com;
//   * an impulse 10 N*s on 1 kg at rest adds KE = 50 J;
//   * a braking impulse -10 N*s on 1 kg moving at 10 m/s removes 50 J;
//   * angular impulse L=5 on I=1 adds 12.5 J of spin KE;
//   * the energy identity (U+KE)_after - (U+KE)_before
//         == (energy_in - energy_out) + (kinetic_in - kinetic_out)
//     holds for every accepted exchange;
//   * the heat channels (energy_in/out) are NOT used for mechanical work;
//   * the state digest/hash is untouched by the ledger (Ledger is not part of State).
//
// RED on the accepted Q2 scratch (0001..0005): uct::Ledger has no mechanical
// channel, so an impulse leaves the KE change unbooked.
#include "uct.hpp"
#include <cmath>
#include <cstdio>
#include <string>
using namespace uct;

template <class L>
concept has_ke_channels = requires(L& l) { l.kinetic_in_J; l.kinetic_out_J; };
template <class E>
concept has_work_decl = requires(E& e) { e.mechanical_energy_J; e.mechanical_declared; };

static State body(double m, double U, double T, double V) {
    State s; s.mass_kg = m; s.internal_energy_J = U; s.temperature_K = T; s.volume_m3 = V;
    s.inertia_kgm2.m[0][0] = s.inertia_kgm2.m[1][1] = s.inertia_kgm2.m[2][2] = 1.0;
    return s;
}
static double ke(const State& s) { Derived d; std::string e; if (!derive(s, d, e)) return NAN; return d.kinetic_J; }
static double e_total(const State& s) { return s.internal_energy_J + ke(s); }
static double lnet(const Ledger& a) {
    return (a.energy_in_J - a.energy_out_J)
#ifdef UCT_R04_KE_CHANNELS
         + (a.kinetic_in_J - a.kinetic_out_J)
#endif
    ;
}

int main() {
    int fail = 0, total = 0;
    auto rec = [&](const char* id, const char* what, bool ok, const std::string& d) {
        ++total; if (!ok) ++fail;
        std::printf("[%s] %s %s — %s\n", ok ? "PASS" : "FAIL", id, what, d.c_str());
    };

    const bool have = has_ke_channels<Ledger>;
    if (!have) {
        // RED: the accepted Q2 scratch has no mechanical channels at all.
        State s = body(1.0, 0.0, 300.0, 1e-3);
        Ledger L; std::string code;
        Exchange ex; ex.kind = ExchangeKind::Source; ex.momentum_kgms = {10, 0, 0};
        const bool okx = apply_exchange(s, ex, L, code);
        const double k = ke(s);
        rec("R10a", "linear impulse 10 N*s on 1 kg at rest: KE 50 J booked in a mechanical channel",
            false, "RED: Ledger has no kinetic channel; ok=" + std::to_string((int)okx) +
            " KE=" + std::to_string(k) + " energy_in_J=" + std::to_string(L.energy_in_J) +
            " (KE change is unbooked)");
        std::printf("TOTAL %d: PASS %d FAIL %d -> RED (no mechanical channel in uct::Ledger)\n", total, total - fail, fail);
        return 1;
    }
#ifdef UCT_R04_KE_CHANNELS
    else {
        // ---- R10a: linear impulse from rest (accelerate) -------------------------------
        {
            State s = body(1.0, 0.0, 300.0, 1e-3);
            Ledger L; std::string code;
            Exchange ex; ex.kind = ExchangeKind::Source; ex.momentum_kgms = {10, 0, 0};
            const bool okx = apply_exchange(s, ex, L, code);
            const double k = ke(s);
            const bool ok = okx && code == "ok" && std::abs(k - 50.0) <= 1e-12 &&
                            std::abs(L.kinetic_in_J - 50.0) <= 1e-12 && L.kinetic_out_J == 0.0 &&
                            L.energy_in_J == 0.0 && L.energy_out_J == 0.0 && s.internal_energy_J == 0.0;
            rec("R10a", "linear impulse 10 N*s on 1 kg at rest: KE=50 J in kinetic_in_J, heat channels stay 0, U unchanged",
                ok, "KE=" + std::to_string(k) + " kinetic_in=" + std::to_string(L.kinetic_in_J) +
                " energy_in=" + std::to_string(L.energy_in_J) + " U=" + std::to_string(s.internal_energy_J));
        }
        // ---- R10b: braking (decelerate, KE -> mechanical sink) -------------------------
        {
            State s = body(1.0, 0.0, 300.0, 1e-3);
            s.momentum_kgms = {10, 0, 0};
            Ledger L; std::string code;
            Exchange ex; ex.kind = ExchangeKind::Sink; ex.momentum_kgms = {-10, 0, 0};
            const bool okx = apply_exchange(s, ex, L, code);
            const double k = ke(s);
            const bool ok = okx && code == "ok" && std::abs(k) <= 1e-15 &&
                            std::abs(L.kinetic_out_J - 50.0) <= 1e-12 && L.kinetic_in_J == 0.0 &&
                            L.energy_out_J == 0.0 && s.internal_energy_J == 0.0;
            rec("R10b", "braking impulse -10 N*s on 1 kg at 10 m/s: KE 50->0 booked in kinetic_out_J, not as heat",
                ok, "KE=" + std::to_string(k) + " kinetic_out=" + std::to_string(L.kinetic_out_J) +
                " energy_out=" + std::to_string(L.energy_out_J));
        }
        // ---- R10c: angular impulse (spin up) -------------------------------------------
        {
            State s = body(1.0, 0.0, 300.0, 1e-3);
            Ledger L; std::string code;
            Exchange ex; ex.kind = ExchangeKind::Source; ex.angular_momentum_kgm2s = {0, 0, 5};
            const bool okx = apply_exchange(s, ex, L, code);
            const double k = ke(s);
            const bool ok = okx && code == "ok" && std::abs(k - 12.5) <= 1e-12 &&
                            std::abs(L.kinetic_in_J - 12.5) <= 1e-12 && L.energy_in_J == 0.0;
            rec("R10c", "angular impulse L=5 on I=1: spin KE=12.5 J in kinetic_in_J, no heat",
                ok, "KE=" + std::to_string(k) + " kinetic_in=" + std::to_string(L.kinetic_in_J));
        }
        // ---- R10d: angular braking -----------------------------------------------------
        {
            State s = body(1.0, 0.0, 300.0, 1e-3);
            s.angular_momentum_kgm2s = {0, 0, 5};
            Ledger L; std::string code;
            Exchange ex; ex.kind = ExchangeKind::Sink; ex.angular_momentum_kgm2s = {0, 0, -5};
            const bool okx = apply_exchange(s, ex, L, code);
            const bool ok = okx && code == "ok" && std::abs(ke(s)) <= 1e-15 &&
                            std::abs(L.kinetic_out_J - 12.5) <= 1e-12 && L.energy_out_J == 0.0;
            rec("R10d", "angular braking L 5->0 on I=1: 12.5 J in kinetic_out_J, no heat",
                ok, "KE=" + std::to_string(ke(s)) + " kinetic_out=" + std::to_string(L.kinetic_out_J));
        }
        // ---- R10e: mass inflow at rest ------------------------------------------------
        {
            State s = body(1.0, 0.0, 300.0, 1e-3);
            s.mode = CompositionMode::Untracked;
            Ledger L; std::string code;
            Exchange ex; ex.kind = ExchangeKind::Source; ex.mass_kg = 1.0;
            const bool okx = apply_exchange(s, ex, L, code);
            const bool ok = okx && code == "ok" && ke(s) == 0.0 &&
                            L.kinetic_in_J == 0.0 && L.kinetic_out_J == 0.0 && L.energy_in_J == 0.0 &&
                            s.mass_kg == 2.0;
            rec("R10e", "mass inflow 1 kg at rest: KE stays 0, no mechanical channel touched",
                ok, "KE=" + std::to_string(ke(s)) + " kin_in=" + std::to_string(L.kinetic_in_J) +
                " kin_out=" + std::to_string(L.kinetic_out_J));
        }
        // ---- R10f: mass inflow onto a moving body (inelastic accretion) --------------
        // m=1, P=10 -> KE=50. Add 1 kg at rest (no momentum): m=2, P=10 -> KE=25.
        // dKE = -25 J: leaving the mechanical channel, booked as kinetic_out_J, NOT as heat.
        {
            State s = body(1.0, 0.0, 300.0, 1e-3);
            s.mode = CompositionMode::Untracked;
            s.momentum_kgms = {10, 0, 0};
            Ledger L; std::string code;
            Exchange ex; ex.kind = ExchangeKind::Source; ex.mass_kg = 1.0;
            const bool okx = apply_exchange(s, ex, L, code);
            const double k = ke(s);
            const bool ok = okx && code == "ok" && std::abs(k - 25.0) <= 1e-12 &&
                            std::abs(L.kinetic_out_J - 25.0) <= 1e-12 && L.energy_out_J == 0.0 &&
                            s.internal_energy_J == 0.0;
            rec("R10f", "mass inflow 1 kg onto 1 kg at 10 m/s: KE 50->25, dKE=-25 J in kinetic_out_J (not heat)",
                ok, "KE=" + std::to_string(k) + " kinetic_out=" + std::to_string(L.kinetic_out_J) +
                " energy_out=" + std::to_string(L.energy_out_J) + " U=" + std::to_string(s.internal_energy_J));
        }
        // ---- R10g: mass outflow carrying its own momentum -----------------------------
        // m=2, P=10 (v=5) -> KE=25. Remove 1 kg with momentum 5 (v=5): m=1, P=5 -> KE=12.5.
        {
            State s = body(2.0, 0.0, 300.0, 1e-3);
            s.mode = CompositionMode::Untracked;
            s.momentum_kgms = {10, 0, 0};
            Ledger L; std::string code;
            Exchange ex; ex.kind = ExchangeKind::Sink; ex.mass_kg = -1.0; ex.momentum_kgms = {-5, 0, 0};
            const bool okx = apply_exchange(s, ex, L, code);
            const double k = ke(s);
            const bool ok = okx && code == "ok" && std::abs(k - 12.5) <= 1e-12 &&
                            std::abs(L.kinetic_out_J - 12.5) <= 1e-12 && L.energy_out_J == 0.0;
            rec("R10g", "mass outflow 1 kg with momentum 5 from m=2,P=10: KE 25->12.5, dKE=-12.5 in kinetic_out_J",
                ok, "KE=" + std::to_string(k) + " kinetic_out=" + std::to_string(L.kinetic_out_J));
        }
        // ---- R10h: full balance identity on a mixed exchange --------------------------
        {
            State s = body(2.0, 1000.0, 300.0, 1e-3);
            s.momentum_kgms = {3, -1, 0.5};
            s.angular_momentum_kgm2s = {0.5, 0, 2};
            s.inertia_kgm2.m[0][0] = 2.0; s.inertia_kgm2.m[1][1] = 2.0; s.inertia_kgm2.m[2][2] = 2.0;
            const double E0 = e_total(s);
            Ledger L; std::string code;
            Exchange ex; ex.kind = ExchangeKind::Source;
            ex.momentum_kgms = {4, 2, -1};
            ex.angular_momentum_kgm2s = {0, 0, 3};
            ex.point_m = {0.2, 0, 0}; ex.has_point = true;
            ex.internal_energy_J = 120.0;
            ex.charge_C = 1.5;
            const bool okx = apply_exchange(s, ex, L, code);
            const double E1 = e_total(s);
            const double lhs = E1 - E0;
            const double rhs = lnet(L);
            const double scale = std::max({1.0, std::abs(E0), std::abs(E1)});
            const bool ok = okx && code == "ok" && std::abs(lhs - rhs) <= 1e-9 * scale &&
                            std::abs(L.energy_in_J - 120.0) <= 1e-9 && L.energy_out_J == 0.0 &&
                            L.kinetic_in_J > 0.0;
            rec("R10h", "mixed exchange: d(U+KE) == (energy_in-energy_out)+(kinetic_in-kinetic_out); heat channel exact 120 J",
                ok, "dE=" + std::to_string(lhs) + " ledger_net=" + std::to_string(rhs) +
                " heat_in=" + std::to_string(L.energy_in_J) + " kin_in=" + std::to_string(L.kinetic_in_J));
        }
        // ---- R10i: invalid / atomic refusal, ledger untouched -------------------------
        {
            State s = body(1.0, 10.0, 300.0, 1e-3);
            s.momentum_kgms = {1, 0, 0};
            const uint64_t h0 = hash_state(s);
            const double U0 = s.internal_energy_J;
            Ledger L; std::string code;
            Exchange ex; ex.kind = ExchangeKind::Sink; ex.internal_energy_J = -1000.0; // U would go negative
            ex.momentum_kgms = {5, 0, 0};
            const bool refused = !apply_exchange(s, ex, L, code);
            const bool ok = refused && code.find("exchange_rejected") != std::string::npos &&
                            hash_state(s) == h0 && s.internal_energy_J == U0 &&
                            L.events == 0 && L.kinetic_in_J == 0.0 && L.kinetic_out_J == 0.0 &&
                            L.energy_in_J == 0.0 && L.energy_out_J == 0.0;
            rec("R10i", "inadmissible U (negative) refused atomically: state hash and ledger untouched",
                ok, "code=" + code + " hash_same=" + std::to_string((int)(hash_state(s) == h0)));
        }
        // ---- R10j: NaN momentum refused atomically ------------------------------------
        {
            State s = body(1.0, 100.0, 300.0, 1e-3);
            const uint64_t h0 = hash_state(s);
            Ledger L; std::string code;
            Exchange ex; ex.kind = ExchangeKind::Source;
            ex.momentum_kgms = {std::nan(""), 0, 0};
            const bool refused = !apply_exchange(s, ex, L, code);
            const bool ok = refused && hash_state(s) == h0 && L.events == 0 &&
                            L.kinetic_in_J == 0.0 && L.kinetic_out_J == 0.0;
            rec("R10j", "NaN impulse refused atomically: state hash and ledger untouched",
                ok, "code=" + code + " hash_same=" + std::to_string((int)(hash_state(s) == h0)));
        }
        // ---- R10k: the "convert dKE into heat" anti-pattern must NOT happen ----------
        // Impulse on a body with U=0 must be ACCEPTED (work comes from the external agent,
        // not from U), U stays 0, and no heat channel is written.
        {
            State s = body(1.0, 0.0, 300.0, 1e-3);
            Ledger L; std::string code;
            Exchange ex; ex.kind = ExchangeKind::Source; ex.momentum_kgms = {10, 0, 0};
            const bool okx = apply_exchange(s, ex, L, code);
            const bool ok = okx && code == "ok" && s.internal_energy_J == 0.0 &&
                            L.energy_in_J == 0.0 && L.energy_out_J == 0.0 &&
                            std::abs(L.kinetic_in_J - 50.0) <= 1e-12;
            rec("R10k", "impulse on U=0 body is accepted (not paid from U) and no heat is written",
                ok, "ok=" + std::to_string((int)okx) + " code=" + code +
                " U=" + std::to_string(s.internal_energy_J) + " heat_in=" + std::to_string(L.energy_in_J) +
                " kin_in=" + std::to_string(L.kinetic_in_J));
        }
        // ---- R10l: state hash/digest is independent of the ledger ---------------------
        {
            State a = body(1.0, 0.0, 300.0, 1e-3);
            const uint64_t h0 = hash_state(a);
            Ledger L; std::string code;
            Exchange ex; ex.kind = ExchangeKind::Source; ex.momentum_kgms = {10, 0, 0};
            apply_exchange(a, ex, L, code);
            // ledger must not enter hash_state: two states that differ only in history hash
            // the same if their fields are equal.  Re-derive an identical state from scratch.
            State b = body(1.0, 0.0, 300.0, 1e-3);
            b.momentum_kgms = {10, 0, 0};
            rec("R10l", "hash_state depends only on State fields (ledger is not serialized into the digest)",
                hash_state(a) == hash_state(b) && h0 != hash_state(a),
                "hash_after=" + std::to_string((unsigned long long)hash_state(a)) +
                " hash_rebuilt=" + std::to_string((unsigned long long)hash_state(b)));
        }
        // ---- R10m: cumulative ledgers accumulate over repeated exchanges -------------
        {
            State s = body(1.0, 0.0, 300.0, 1e-3);
            Ledger L; std::string code;
            Exchange plus; plus.kind = ExchangeKind::Source; plus.momentum_kgms = {10, 0, 0};
            Exchange minus; minus.kind = ExchangeKind::Sink; minus.momentum_kgms = {-10, 0, 0};
            const bool ok1 = apply_exchange(s, plus, L, code);
            const bool ok2 = apply_exchange(s, minus, L, code);
            const bool ok = ok1 && ok2 && std::abs(L.kinetic_in_J - 50.0) <= 1e-12 &&
                            std::abs(L.kinetic_out_J - 50.0) <= 1e-12 && L.events == 2 &&
                            std::abs(ke(s)) <= 1e-15 && L.energy_in_J == 0.0 && L.energy_out_J == 0.0;
            rec("R10m", "accelerate then brake: kinetic_in=50, kinetic_out=50, events=2, KE back to 0",
                ok, "kin_in=" + std::to_string(L.kinetic_in_J) + " kin_out=" + std::to_string(L.kinetic_out_J) +
                " events=" + std::to_string(L.events));
        }
    }
#endif
    std::printf("TOTAL %d: PASS %d FAIL %d\n", total, total - fail, fail);
    return fail ? 1 : 0;
}
