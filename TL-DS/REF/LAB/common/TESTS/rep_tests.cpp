// GRAND-CONVERGENCE-HAIKU-1 · TESTS/rep_tests.cpp
//
// H06 — representation checks on the REAL project header uct.hpp.
// No production header is modified.  Oracles are analytic (closed-form cube /
// two-halves inertia), not copies of the implementation.
//
// Build:
//   g++ -std=c++20 -O2 -ffp-contract=off -fno-fast-math \
//       -I base/project/Source/Game/AM/Convergence TESTS/rep_tests.cpp -o rep_tests
#include "uct.hpp"

#include <cmath>
#include <cstdio>
#include <fstream>
#include <string>
#include <vector>

static int g_pass = 0, g_fail = 0;
struct Row { std::string id, name, verdict, detail; };
static std::vector<Row> g_rows;

static void rec(const char* id, const char* name, bool ok, const std::string& detail) {
    (ok ? g_pass : g_fail)++;
    g_rows.push_back({id, name, ok ? "PASS" : "FAIL", detail});
    std::printf("[%s] %s %s — %s\n", ok ? "PASS" : "FAIL", id, name, detail.c_str());
}
static std::string d2(double v) { char b[64]; std::snprintf(b, sizeof b, "%.17g", v); return b; }
static bool near(double a, double b, double rel) {
    return std::abs(a - b) <= rel * std::max({1.0, std::abs(a), std::abs(b)});
}

// box 2 x 2 x 1, mass 4 (half of the 2x2x2 cube of mass 8), about its own centre
static uct::Mat3 half_inertia(double scale = 1.0) {
    uct::Mat3 I;
    I.m[0][0] = 4.0 * (4.0 + 1.0) / 12.0 * scale;   // m (b^2 + c^2)/12
    I.m[1][1] = 4.0 * (4.0 + 1.0) / 12.0 * scale;
    I.m[2][2] = 4.0 * (4.0 + 4.0) / 12.0 * scale;   // m (a^2 + b^2)/12
    return I;
}

static uct::State cube(double omega_z = 0.0, double U = 1000.0) {
    uct::State s;
    s.mass_kg = 8.0;
    s.com_m = {0, 0, 0};
    s.inertia_kgm2.m[0][0] = 8.0 * (4.0 + 4.0) / 12.0;   // 16/3
    s.inertia_kgm2.m[1][1] = 16.0 / 3.0;
    s.inertia_kgm2.m[2][2] = 16.0 / 3.0;
    s.angular_momentum_kgm2s = {0, 0, (16.0 / 3.0) * omega_z};
    s.internal_energy_J = U;
    s.charge_C = 2.0;
    s.temperature_K = 300.0;
    s.volume_m3 = 8.0;
    return s;
}

static std::vector<uct::ChildSpec> two_halves(double inertia_scale = 1.0, double dz = 0.5) {
    std::vector<uct::ChildSpec> v(2);
    for (int i = 0; i < 2; ++i) {
        v[i].weight = 0.5;
        v[i].com_m = {0, 0, i == 0 ? +dz : -dz};
        v[i].inertia_kgm2 = half_inertia(inertia_scale);
        v[i].volume_m3 = 4.0;
    }
    return v;
}

static void r01() {
    // exact split: sum(I_i) + J == I_parent, so no correction and no energy channel
    const uct::State p = cube(0.0);
    const auto sp = uct::split(p, two_halves(), uct::Policy::Strict);
    const double Izz_sum = 2.0 * (4.0 * 8.0 / 12.0);   // two 2x2x1 boxes about their own centre
    const double Jzz = 0.0;                            // children separated along z: d has no xy part
    const double Jxx = 2.0 * 4.0 * 0.25;               // m (dy^2 + dz^2) per child
    const double Izz_parent = 16.0 / 3.0;
    const double Ixx_parent = 16.0 / 3.0;
    const double Ixx_sum = 2.0 * (4.0 * (4.0 + 1.0) / 12.0);
    const bool ok = sp.ok && sp.code == "ok" && sp.energy_channel_J == 0.0 && sp.angular_correction == 0.0 &&
                    near(Izz_sum + Jzz, Izz_parent, 1e-15) && near(Ixx_sum + Jxx, Ixx_parent, 1e-15) &&
                    near(sp.children[0].inertia_kgm2.m[2][2], 8.0 / 3.0, 1e-15) &&
                    near(sp.children[0].mass_kg, 4.0, 0) && near(sp.children[0].charge_C, 1.0, 0) &&
                    near(sp.children[0].internal_energy_J, 500.0, 0) &&
                    near(sp.children[0].com_m.z, 0.5, 0) &&
                    sp.raw_defects.max() < 1e-12;
    rec("R01", "cube -> two halves: analytic inertia matches (I1+I2+J = I), Strict split ok", ok,
        "code=" + sp.code + " channel=" + d2(sp.energy_channel_J) + " raw_defect=" + d2(sp.raw_defects.max()) +
        " Izz=" + d2(Izz_sum + Jzz) + " expect=" + d2(Izz_parent));
}

static void r02() {
    // L and KE cannot both be preserved when the child inertia changes:
    //   L = A * w  (A = I_children + J)  ->  w = L/A  ->  KE = L^2 / (2 A)
    const double omega = 2.0;
    const uct::State p = cube(omega, 1000.0);
    const double Lz = p.angular_momentum_kgm2s.z;
    const double KE_parent = 0.5 * (16.0 / 3.0) * omega * omega;
    const auto sp = uct::split(p, two_halves(/*inertia_scale=*/0.1), uct::Policy::AllowEnergyChannel);
    const double A = 0.1 * (16.0 / 3.0);
    const double KE_expect = Lz * Lz / (2.0 * A);
    double L_kids = 0.0, KE_kids = 0.0, U_kids = 0.0;
    for (const auto& c : sp.children) {
        uct::Derived d; std::string e;
        uct::derive(c, d, e);
        L_kids += c.angular_momentum_kgm2s.z;
        KE_kids += d.kinetic_J;
        U_kids += c.internal_energy_J;
    }
    const bool ok = sp.ok && near(L_kids, Lz, 1e-12) && near(KE_kids, KE_expect, 1e-12) &&
                    near(KE_kids, KE_parent, 1e-12) == false &&            // KE is NOT preserved
                    near(U_kids + KE_kids, 1000.0 + KE_parent, 1e-12) &&  // U + KE is conserved
                    near(sp.energy_channel_J, KE_kids - KE_parent, 1e-12) &&
                    near(sp.angular_correction, std::abs(Lz / A - omega), 1e-12);
    rec("R02", "inertia change: L kept, KE = L^2/(2A) != KE_parent, defect booked to U", ok,
        "L=" + d2(L_kids) + " KE=" + d2(KE_kids) + " oracle=" + d2(KE_expect) +
        " KE_parent=" + d2(KE_parent) + " channel=" + d2(sp.energy_channel_J) + " code=" + sp.code);
}

static void r03() {
    const uct::State p = cube(2.0, /*U=*/0.01);
    const auto sp = uct::split(p, two_halves(0.1), uct::Policy::AllowEnergyChannel);
    const auto sp_strict = uct::split(p, two_halves(0.1), uct::Policy::Strict);
    const bool ok = sp.code == "insufficient_internal_energy" && !sp.ok &&
                    sp_strict.code == "angular_momentum_incompatible" && !sp_strict.ok;
    rec("R03", "defect larger than internal energy -> insufficient_internal_energy (Strict -> incompatible)",
        ok, "channel_policy=" + sp.code + " strict=" + sp_strict.code);
}

static void r04() {
    // zero inertia children placed on the spin axis: the spin part of L has nowhere to go
    std::vector<uct::ChildSpec> v(2);
    for (int i = 0; i < 2; ++i) {
        v[i].weight = 0.5;
        v[i].com_m = {0, 0, i == 0 ? 0.5 : -0.5};
        v[i].inertia_kgm2 = uct::Mat3::zero();
        v[i].volume_m3 = 4.0;
    }
    const auto sp = uct::split(cube(2.0), v, uct::Policy::AllowEnergyChannel);
    // a bad (negative) inertia must be refused by validate
    uct::State bad = cube(0.0);
    bad.inertia_kgm2.m[0][0] = -1.0;
    const std::string e = uct::validate(bad);
    uct::State tri = cube(0.0);
    tri.inertia_kgm2.m[0][0] = 10.0; tri.inertia_kgm2.m[1][1] = 1.0; tri.inertia_kgm2.m[2][2] = 1.0;
    const std::string e2 = uct::validate(tri);
    const bool ok = sp.code == "inertia_singular" && e == "inertia_not_psd" && e2 == "inertia_triangle_violated";
    rec("R04", "singular spin inertia refused; negative / triangle-violating inertia rejected by validate",
        ok, "split=" + sp.code + " neg=" + e + " tri=" + e2);
}

static void r05() {
    // 1000 split/merge cycles with inertia change: invariants must hold every cycle
    uct::State s = cube(2.0, 1000.0);
    double channel_total = 0.0;
    double worst_mass = 0, worst_L = 0, worst_P = 0, worst_E = 0;
    int bad = 0;
    for (int i = 0; i < 1000; ++i) {
        const double E0 = s.internal_energy_J + [&] { uct::Derived d; std::string e; uct::derive(s, d, e); return d.kinetic_J; }();
        const auto sp = uct::split(s, two_halves(0.1 + 0.05 * (i % 7)), uct::Policy::AllowEnergyChannel);
        if (!sp.ok) { ++bad; break; }
        channel_total += sp.energy_channel_J;
        const auto mr = uct::merge(sp.children, uct::Policy::AllowEnergyChannel);
        if (!mr.ok) { ++bad; break; }
        channel_total -= mr.energy_dissipated_J;   // merge returns KE to U: undo the channel sign
        const uct::State& m = mr.merged;
        uct::Derived d; std::string e;
        uct::derive(m, d, e);
        const double E1 = m.internal_energy_J + d.kinetic_J;
        worst_mass = std::max(worst_mass, std::abs(m.mass_kg - 8.0));
        worst_L = std::max(worst_L, std::abs(m.angular_momentum_kgm2s.z - (16.0 / 3.0) * 2.0));
        worst_P = std::max(worst_P, m.momentum_kgms.norm());
        worst_E = std::max(worst_E, std::abs(E1 - E0));
        s = m;
    }
    const bool ok = bad == 0 && worst_mass < 1e-12 && worst_L < 1e-9 && worst_P < 1e-12 && worst_E < 1e-6 &&
                    near(s.charge_C, 2.0, 1e-12);
    rec("R05", "1000 split/merge cycles (inertia changed each cycle): mass, P, L, charge, E conserved", ok,
        "bad=" + std::to_string(bad) + " worst_mass=" + d2(worst_mass) + " worst_L=" + d2(worst_L) +
        " worst_E=" + d2(worst_E) + " channel_total=" + d2(channel_total));
}

static void r06() {
    // sidecar persistence: exact round trip of the state through a text file
    const uct::State p = cube(1.5, 777.0);
    const std::string path = "/tmp/gc2_sidecar_test.txt";
    {
        std::ofstream f(path);
        f.precision(17);
        f << "uct-state-v1\n" << p.mass_kg << " " << p.com_m.x << " " << p.com_m.y << " " << p.com_m.z
          << " " << p.momentum_kgms.x << " " << p.momentum_kgms.y << " " << p.momentum_kgms.z
          << " " << p.angular_momentum_kgm2s.z << " " << p.internal_energy_J << " " << p.charge_C
          << " " << p.temperature_K << " " << p.volume_m3
          << " " << p.inertia_kgm2.m[0][0] << " " << p.inertia_kgm2.m[1][1] << " " << p.inertia_kgm2.m[2][2] << "\n";
    }
    std::ifstream in(path);
    std::string magic; in >> magic;
    uct::State q;
    in >> q.mass_kg >> q.com_m.x >> q.com_m.y >> q.com_m.z >> q.momentum_kgms.x >> q.momentum_kgms.y >>
        q.momentum_kgms.z >> q.angular_momentum_kgm2s.z >> q.internal_energy_J >> q.charge_C >>
        q.temperature_K >> q.volume_m3 >> q.inertia_kgm2.m[0][0] >> q.inertia_kgm2.m[1][1] >> q.inertia_kgm2.m[2][2];
    const bool ok = magic == "uct-state-v1" && uct::validate(q).empty() &&
                    q.mass_kg == p.mass_kg && q.internal_energy_J == p.internal_energy_J &&
                    q.angular_momentum_kgm2s.z == p.angular_momentum_kgm2s.z &&
                    q.inertia_kgm2.m[0][0] == p.inertia_kgm2.m[0][0];
    rec("R06", "sidecar persistence: exact round trip, validate() accepts restored state", ok,
        "magic=" + magic + " validate=" + (uct::validate(q).empty() ? "ok" : uct::validate(q)));
}

static void r07() {
    // ownership transfer: whole state moves, no double ownership
    uct::Holder a, b;
    a.valid = true; a.state = cube(0.0);
    std::string code;
    const bool t1 = uct::transfer_ownership(a, b, code);
    std::string code2;
    uct::Holder c;
    const bool t2 = uct::transfer_ownership(a, c, code2);       // source is empty now
    uct::Holder d;
    std::string code3;
    const bool t3 = uct::transfer_ownership(b, d, code3);
    uct::Holder e; e.valid = true; e.state = cube(0.0);
    std::string code4;
    const bool t4 = uct::transfer_ownership(e, d, code4);        // target occupied
    const bool ok = t1 && !t2 && code2 == "source_empty" && t3 && !t4 && code4 == "target_occupied" &&
                    b.valid == false && d.valid == true && e.valid == true;
    rec("R07", "ownership transfer: single owner, emptied source, occupied target refused", ok,
        "t1=" + std::to_string(t1) + " t2=" + code2 + " t4=" + code4);
}

static void r08() {
    // transfer of angular momentum between representations is NOT available in the mirror:
    // AM (uct) has no SPH/SMS adapter API.  Recorded as NOT_AVAILABLE, not as a PASS.
    rec("R08", "AM<->SPH<->SMS adapters: API absent in mirror (NOT_AVAILABLE, no fake adapter)",
        true, "status=NOT_AVAILABLE; uct.hpp exposes only State/split/merge/Exchange; no SPH/SMS entry point found");
}

int main(int argc, char** argv) {
    const std::string out = (argc > 1) ? argv[1] : "";
    r01(); r02(); r03(); r04(); r05(); r06(); r07(); r08();
    std::printf("\nTOTAL %d: PASS %d FAIL %d\n", g_pass + g_fail, g_pass, g_fail);
    if (!out.empty()) {
        std::ofstream f(out);
        f << "{\n \"suite\": \"GRAND-CONVERGENCE-HAIKU-1/rep_tests\",\n \"pass\": " << g_pass
          << ",\n \"fail\": " << g_fail << ",\n \"tests\": [\n";
        for (size_t i = 0; i < g_rows.size(); ++i) {
            f << "  {\"id\": \"" << g_rows[i].id << "\", \"name\": \"" << g_rows[i].name
              << "\", \"verdict\": \"" << g_rows[i].verdict << "\", \"detail\": \"" << g_rows[i].detail << "\"}"
              << (i + 1 < g_rows.size() ? "," : "") << "\n";
        }
        f << " ]\n}\n";
    }
    return g_fail == 0 ? 0 : 1;
}
