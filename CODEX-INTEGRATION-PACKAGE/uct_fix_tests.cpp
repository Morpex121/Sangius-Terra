// OPUS fix verification · UCT-X1: apply_exchange must work for bodies whose composition is
// "not tracked" (empty), as produced by the AM/SMS/WMS/SPH adapters.  Run against FIXES/uct.hpp.
#include "uct.hpp"
#include "uct_adapters.hpp"
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>
using namespace uct;
static int g_pass = 0, g_fail = 0;
static std::vector<std::string> g_rec;
static void check(bool ok, const std::string& name, const std::string& detail = "") {
    if (ok) ++g_pass; else { ++g_fail; std::cerr << "FAIL " << name << " " << detail << "\n"; }
    std::ostringstream o; o.precision(6);
    o << "  {\"name\":\"" << name << "\",\"ok\":" << (ok ? "true" : "false") << ",\"detail\":\"" << detail << "\"}";
    g_rec.push_back(o.str());
}
int main(int argc, char** argv) {
    const std::string out = argc > 1 ? argv[1] : "uct_fix_tests.json";
    Ledger led; std::string code;

    // 1. AM body (no composition) accepts an exchange
    {
        adapters::AmBody b; b.mass_kg = 2.0; b.com_m = Vec3(1, 0, 0); b.velocity_m_s = Vec3(0, 0, 0);
        b.inertia_kgm2 = Mat3::identity(); b.id = 1;
        State s = adapters::am_to_state(b);
        Exchange ex; ex.mass_kg = 0.5; ex.internal_energy_J = 100.0;
        const bool ok = apply_exchange(s, ex, led, code);
        check(ok && std::abs(s.mass_kg - 2.5) < 1e-12 && std::abs(s.internal_energy_J - 100.0) < 1e-12,
              "fix/am_body_exchange_ok", code);
    }
    // 2. SPH particle accepts an exchange
    {
        adapters::SphParticle p; p.mass_kg = 0.01; p.pos_m = Vec3(0, 0, 0); p.vel_m_s = Vec3(0, 0, 0);
        State s = adapters::sph_to_state(p);
        Exchange ex; ex.mass_kg = 0.01;
        const bool ok = apply_exchange(s, ex, led, code);
        check(ok && std::abs(s.mass_kg - 0.02) < 1e-12, "fix/sph_body_exchange_ok", code);
    }
    // 3. a body WITH tracked composition still requires species to match the mass
    {
        State st = from_mass_points({{1.0, Vec3(0, 0, 0)}}, Vec3(0, 0, 0), Vec3(0, 0, 0), 0.0, 1.0, 0.01);
        st.composition = {{1u, 0.6}, {2u, 0.4}};
        Exchange bad; bad.mass_kg = 1.0;                    // no species carried
        const State snap = st;
        const bool ok = apply_exchange(st, bad, led, code);
        check(!ok && code == "exchange_composition_mismatch" && st.mass_kg == snap.mass_kg,
              "fix/tracked_composition_still_checked", code);
    }
    // 4. an exchange that carries species turns tracking ON and must then be consistent
    {
        State st = from_mass_points({{1.0, Vec3(0, 0, 0)}}, Vec3(0, 0, 0), Vec3(0, 0, 0), 0.0, 1.0, 0.01);
        Exchange ex; ex.mass_kg = 1.0; ex.composition = {{1u, 0.5}};   // species do not sum to the new mass
        const bool ok = apply_exchange(st, ex, led, code);
        check(!ok && code == "exchange_composition_mismatch", "fix/species_carrying_exchange_checked", code);
        // species that cover the WHOLE resulting mass are accepted
        Exchange ex2; ex2.mass_kg = 1.0; ex2.composition = {{1u, 1.0}, {2u, 1.0}};
        const bool ok2 = apply_exchange(st, ex2, led, code);
        check(ok2 && std::abs(st.mass_kg - 2.0) < 1e-12, "fix/species_carrying_exchange_ok", code);
        // partial species on an untracked body are rejected (tracking cannot start half-way)
        State st2 = from_mass_points({{1.0, Vec3(0, 0, 0)}}, Vec3(0, 0, 0), Vec3(0, 0, 0), 0.0, 1.0, 0.01);
        Exchange ex3; ex3.mass_kg = 1.0; ex3.composition = {{1u, 1.0}};
        check(!apply_exchange(st2, ex3, led, code) && code == "exchange_composition_mismatch",
              "fix/partial_species_on_untracked_rejected", code);
    }
    // 5. rejected exchange is still atomic
    {
        adapters::AmBody b; b.mass_kg = 1.0; b.com_m = Vec3(0, 0, 0); b.velocity_m_s = Vec3(0, 0, 0);
        b.inertia_kgm2 = Mat3::identity(); b.id = 2;
        State s = adapters::am_to_state(b);
        Exchange bad; bad.mass_kg = -5.0;
        const State snap = s;
        const bool ok = apply_exchange(s, bad, led, code);
        check(!ok && hash_state(s) == hash_state(snap), "fix/rejected_exchange_atomic", code);
    }
    // 6. the original suite's scenario (demo body with composition) still passes
    {
        auto pts = std::vector<MassPoint>{{0.5, Vec3(0.1, 0, 0)}, {0.5, Vec3(-0.1, 0, 0)}};
        State st = from_mass_points(pts, Vec3(0.3, 0, 0), Vec3(0, 0, 0.4), 1e-6, 12.0, 0.02);
        st.composition = {{1u, 0.6}, {2u, 0.4}};
        Exchange ex; ex.mass_kg = 0.5; ex.charge_C = 1.0; ex.internal_energy_J = 10.0;
        ex.momentum_kgms = Vec3(1, 0, 0); ex.point_m = Vec3(0, 0, 1); ex.has_point = true;
        ex.composition = {{1u, 0.3}, {2u, 0.2}};
        const State before = st;
        const bool ok = apply_exchange(st, ex, led, code);
        check(ok && (st.angular_momentum_kgm2s - before.angular_momentum_kgm2s - Vec3(0, 1, 0)).norm() < 1e-12,
              "fix/legacy_exchange_scenario", code);
    }

    std::ostringstream all;
    all << "{\n \"pass\": " << g_pass << ", \"fail\": " << g_fail << ",\n \"tests\": [\n";
    for (size_t i = 0; i < g_rec.size(); ++i) all << g_rec[i] << (i + 1 < g_rec.size() ? ",\n" : "\n");
    all << " ]\n}\n";
    std::ofstream f(out); f << all.str();
    std::cout << "uct_fix pass=" << g_pass << " fail=" << g_fail << "\n";
    return g_fail == 0 ? 0 : 1;
}
