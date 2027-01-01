// POST-OPUS HAIKU · PROBES/r11_r04_ke_declared_work.cpp
// R04 — alternative candidate 0007 (variant B of ADR-0003):
// the external agent must DECLARE the mechanical work of an exchange.
//   * exchange that changes KE and declares matching work -> accepted, booked in
//     kinetic_in/out_J (heat channels untouched);
//   * exchange that changes KE and declares nothing -> refused atomically;
//   * exchange that declares a wrong value -> refused atomically;
//   * exchange with zero KE change (pure heat) needs no declaration and stays accepted.
#include "uct.hpp"
#include <cmath>
#include <cstdio>
#include <string>
using namespace uct;
template <class E>
concept has_decl = requires(E& e) { e.mechanical_energy_J; e.mechanical_declared; };
static State body(double m, double U, double T, double V) {
    State s; s.mass_kg = m; s.internal_energy_J = U; s.temperature_K = T; s.volume_m3 = V;
    s.inertia_kgm2.m[0][0] = s.inertia_kgm2.m[1][1] = s.inertia_kgm2.m[2][2] = 1.0;
    return s;
}
int main() {
    int fail = 0, total = 0;
    auto rec = [&](const char* id, const char* what, bool ok, const std::string& d) {
        ++total; if (!ok) ++fail;
        std::printf("[%s] %s %s — %s\n", ok ? "PASS" : "FAIL", id, what, d.c_str());
    };
    if (!has_decl<Exchange>) {
        State s = body(1.0, 0.0, 300.0, 1e-3);
        Ledger L; std::string code;
        Exchange ex; ex.kind = ExchangeKind::Source; ex.momentum_kgms = {10, 0, 0};
        const bool okx = apply_exchange(s, ex, L, code);
        rec("R11a", "momentum-only exchange without declared mechanical work must be refused (strict)",
            !okx, "accepted w/o declaration: ok=" + std::to_string((int)okx) + " code=" + code);
        std::printf("TOTAL %d: PASS %d FAIL %d -> RED (no declared-work contract)\n", total, total - fail, fail);
        return 1;
    }
#ifdef UCT_R04_DECLARED_WORK
    else {
        // declared matching -> accepted
        {
            State s = body(1.0, 0.0, 300.0, 1e-3);
            Ledger L; std::string code;
            Exchange ex; ex.kind = ExchangeKind::Source; ex.momentum_kgms = {10, 0, 0};
            ex.mechanical_declared = true; ex.mechanical_energy_J = 50.0;
            const bool okx = apply_exchange(s, ex, L, code);
            Derived d; std::string e; derive(s, d, e);
            const bool ok = okx && code == "ok" && std::abs(d.kinetic_J - 50.0) <= 1e-12 &&
                            std::abs(L.kinetic_in_J - 50.0) <= 1e-12 && L.energy_in_J == 0.0;
            rec("R11a", "declared work 50 J matches impulse 10 N*s: accepted, KE=kinetic_in=50, no heat",
                ok, "ok=" + std::to_string((int)okx) + " code=" + code +
                " KE=" + std::to_string(d.kinetic_J) + " kin_in=" + std::to_string(L.kinetic_in_J));
        }
        // undeclared -> refused atomically
        {
            State s = body(1.0, 0.0, 300.0, 1e-3);
            const uint64_t h0 = hash_state(s);
            Ledger L; std::string code;
            Exchange ex; ex.kind = ExchangeKind::Source; ex.momentum_kgms = {10, 0, 0};
            const bool refused = !apply_exchange(s, ex, L, code);
            const bool ok = refused && code == "mechanical_energy_undeclared" &&
                            hash_state(s) == h0 && L.events == 0 &&
                            L.kinetic_in_J == 0.0 && L.kinetic_out_J == 0.0;
            rec("R11b", "undeclared momentum impulse refused atomically (no silent work, state/ledger untouched)",
                ok, "code=" + code + " hash_same=" + std::to_string((int)(hash_state(s) == h0)));
        }
        // declared wrong -> refused atomically
        {
            State s = body(1.0, 0.0, 300.0, 1e-3);
            const uint64_t h0 = hash_state(s);
            Ledger L; std::string code;
            Exchange ex; ex.kind = ExchangeKind::Source; ex.momentum_kgms = {10, 0, 0};
            ex.mechanical_declared = true; ex.mechanical_energy_J = 40.0;
            const bool refused = !apply_exchange(s, ex, L, code);
            const bool ok = refused && code == "mechanical_energy_mismatch" &&
                            hash_state(s) == h0 && L.events == 0;
            rec("R11c", "declared 40 J vs actual 50 J mismatch refused atomically", ok,
                "code=" + code + " hash_same=" + std::to_string((int)(hash_state(s) == h0)));
        }
        // pure heat (zero KE change) needs no declaration
        {
            State s = body(1.0, 1000.0, 300.0, 1e-3);
            Ledger L; std::string code;
            Exchange ex; ex.kind = ExchangeKind::Source; ex.internal_energy_J = 100.0;
            const bool okx = apply_exchange(s, ex, L, code);
            const bool ok = okx && code == "ok" && s.internal_energy_J == 1100.0 &&
                            L.energy_in_J == 100.0 && L.kinetic_in_J == 0.0 && L.kinetic_out_J == 0.0;
            rec("R11d", "pure heat exchange (dKE=0): accepted without declaration, heat channel exact",
                ok, "code=" + code + " U=" + std::to_string(s.internal_energy_J) +
                " heat_in=" + std::to_string(L.energy_in_J));
        }
        // braking with negative declared work
        {
            State s = body(1.0, 0.0, 300.0, 1e-3);
            s.momentum_kgms = {10, 0, 0};
            Ledger L; std::string code;
            Exchange ex; ex.kind = ExchangeKind::Sink; ex.momentum_kgms = {-10, 0, 0};
            ex.mechanical_declared = true; ex.mechanical_energy_J = -50.0;
            const bool okx = apply_exchange(s, ex, L, code);
            const bool ok = okx && code == "ok" && std::abs(L.kinetic_out_J - 50.0) <= 1e-12 &&
                            L.energy_out_J == 0.0;
            rec("R11e", "braking with declared -50 J: accepted, kinetic_out=50, no heat",
                ok, "code=" + code + " kin_out=" + std::to_string(L.kinetic_out_J));
        }
        // existing caller style (contact_model / k2a_05) is refused -> document breakage
        {
            State s = body(1.0, 1000.0, 300.0, 1e-3);
            s.momentum_kgms = {10, 0, 0};
            Ledger L; std::string code;
            Exchange ex; ex.kind = ExchangeKind::Sink;
            ex.momentum_kgms = {-10, 0, 0}; ex.internal_energy_J = 50.0;   // k2a_05 style
            const bool okx = apply_exchange(s, ex, L, code);
            rec("R11f", "caller style of accepted k2a_05 (impulse + heat, no declaration) is refused by variant B",
                !okx && code == "mechanical_energy_undeclared",
                "ok=" + std::to_string((int)okx) + " code=" + code);
        }
    }
#endif
    std::printf("TOTAL %d: PASS %d FAIL %d\n", total, total - fail, fail);
    return fail ? 1 : 0;
}
