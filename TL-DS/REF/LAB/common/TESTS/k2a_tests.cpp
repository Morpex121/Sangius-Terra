// GRAND-CONVERGENCE-HAIKU-1 · TESTS/k2a_tests.cpp
//
// H-B / K2a experiment: can "fall -> impact -> destruction" be composed on a
// single uct::split without new formulas?
//
// No production header is modified.  The experiment uses only the real
// project header uct.hpp (State, derive, validate, split, merge, apply_exchange)
// and its analytic oracles (energy conservation, kinematics v = sqrt(2 g h)).
//
// Verdicts:
//   K2A-01  free-fall impact energy is kinematic: KE = m g h, v = sqrt(2 g h)
//   K2A-02  ONE split on a falling body: fragments keep P, L, KE -> no impact
//   K2A-03  the only way ONE split books KE -> U is an inconsistent child
//           inertia (AllowEnergyChannel): geometry defect 200%, P still falling
//   K2A-04  impact = merge(ground, body) [inelastic, kinetic_to_internal] then
//           split -> destruction.  Two ops, no new formula.
//   K2A-05  impact = apply_exchange(-P, +KE) then split -> destruction.
//           Two ops, ledger calls the KE "energy_in", not a conversion channel.
//
// Build:
//   g++ -std=c++20 -O2 -ffp-contract=off -fno-fast-math \
//       -I base/project/Source/Game/AM/Convergence TESTS/k2a_tests.cpp -o k2a_tests
// Run: ./k2a_tests out.json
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

static constexpr double kG = 9.80665;
static constexpr double kBodyMass = 8.0;      // cube 2 x 2 x 2
static constexpr double kBodyH = 1.0;         // fall height, m
static constexpr double kBodyU0 = 1000.0;

static uct::Mat3 diag3(double a, double b, double c) {
    uct::Mat3 m; m.m[0][0] = a; m.m[1][1] = b; m.m[2][2] = c; return m;
}

// body at the moment of contact: com z = 1 m, momentum straight down, spin about z
static uct::State body_at_impact(double vz, double omega_z) {
    uct::State s;
    s.mass_kg = kBodyMass;
    s.inertia_kgm2 = diag3(16.0 / 3.0, 16.0 / 3.0, 16.0 / 3.0);
    s.com_m = {0.0, 0.0, kBodyH};
    s.momentum_kgms = {0.0, 0.0, -kBodyMass * vz};
    s.angular_momentum_kgm2s = s.com_m.cross(s.momentum_kgms) + s.inertia_kgm2 * uct::Vec3{0.0, 0.0, omega_z};
    s.internal_energy_J = kBodyU0;
    s.temperature_K = 300.0;
    s.volume_m3 = 8.0;
    return s;
}

// two 2 x 2 x 1 halves of the cube, about their own centres
static uct::Mat3 half_inertia(double scale) {
    return diag3(scale * 5.0 / 3.0, scale * 5.0 / 3.0, scale * 8.0 / 3.0);
}
static std::vector<uct::ChildSpec> halves(double inertia_scale, const uct::Vec3& centre) {
    std::vector<uct::ChildSpec> v(2);
    for (int i = 0; i < 2; ++i) {
        v[i].weight = 0.5;
        v[i].com_m = {centre.x, centre.y, centre.z + (i == 0 ? 0.5 : -0.5)};
        v[i].inertia_kgm2 = half_inertia(inertia_scale);
        v[i].volume_m3 = 4.0;
    }
    return v;
}

static double total_ke(const std::vector<uct::State>& v) {
    double s = 0.0;
    for (const auto& c : v) { uct::Derived d; std::string e; uct::derive(c, d, e); s += d.kinetic_J; }
    return s;
}
static uct::Vec3 total_p(const std::vector<uct::State>& v) {
    uct::Vec3 p; for (const auto& c : v) p = p + c.momentum_kgms; return p;
}
static uct::Vec3 total_l(const std::vector<uct::State>& v) {
    uct::Vec3 l; for (const auto& c : v) l = l + c.angular_momentum_kgm2s; return l;
}

static void k2a01() {
    // impact velocity from energy conservation: m g h = m v^2 / 2
    const double v = std::sqrt(2.0 * kG * kBodyH);
    const uct::State s = body_at_impact(v, 0.0);
    uct::Derived d; std::string e;
    const bool ok = uct::derive(s, d, e) && uct::validate(s).empty() &&
                    near(d.kinetic_J, kBodyMass * kG * kBodyH, 1e-14) &&
                    near(s.momentum_kgms.z, -std::sqrt(2.0 * kBodyMass * kBodyMass * kG * kBodyH), 1e-14);
    rec("K2A-01", "free-fall impact state: KE = m g h, v = sqrt(2 g h) (kinematics, not a library formula)",
        ok, "v=" + d2(v) + " KE=" + d2(d.kinetic_J) + " mgh=" + d2(kBodyMass * kG * kBodyH));
}

static void k2a02() {
    // One split, exact geometry: the fragments keep falling with the impact velocity.
    const double v = std::sqrt(2.0 * kG * kBodyH);
    const uct::State p = body_at_impact(v, 0.0);
    uct::Derived dp; std::string e; uct::derive(p, dp, e);
    const uct::SplitResult sr = uct::split(p, halves(1.0, p.com_m), uct::Policy::AllowEnergyChannel);
    const double ke = total_ke(sr.children);
    const uct::Vec3 P = total_p(sr.children);
    const uct::Vec3 L = total_l(sr.children);
    const bool ok = sr.ok && near(ke, dp.kinetic_J, 1e-12) &&
                    near(P.norm(), p.momentum_kgms.norm(), 1e-12) && near(P.z, p.momentum_kgms.z, 1e-12) &&
                    near(L.norm(), p.angular_momentum_kgm2s.norm(), 1e-12) &&
                    near(sr.energy_channel_J, 0.0, 0.0) && sr.channels.empty();
    rec("K2A-02", "ONE exact split of a falling body: fragments still carry 100% of impact KE -> not an impact",
        ok, "code=" + sr.code + " KE kids=" + d2(ke) + " parent=" + d2(dp.kinetic_J) +
        " Pz=" + d2(P.z) + " channel=" + d2(sr.energy_channel_J));
}

static void k2a03() {
    // To make ONE split book KE -> U the child inertia must be inconsistent with
    // the geometry (AllowEnergyChannel).  Parent spins about z.
    const double v = std::sqrt(2.0 * kG * kBodyH);
    const double omega = 3.0;
    const double scale = 3.0;                       // 3x the geometric half inertia
    const uct::State p = body_at_impact(v, omega);
    uct::Derived dp; std::string e; uct::derive(p, dp, e);
    const uct::SplitResult sr = uct::split(p, halves(scale, p.com_m), uct::Policy::AllowEnergyChannel);
    // geometry defect: (sum I_child + J) - I_parent, zz component
    const uct::Mat3 A = diag3(0, 0, 2.0 * half_inertia(scale).m[2][2]);   // J_zz = 0 (halves on the spin axis)
    const double parent_Izz = p.inertia_kgm2.m[2][2];
    const double idefect = std::abs(A.m[2][2] - parent_Izz) / parent_Izz;
    const double ke_parent = dp.kinetic_J, ke_kids = total_ke(sr.children);
    const bool ok = sr.ok && near(idefect, 2.0, 1e-12) &&
                    near(ke_kids, ke_parent + sr.energy_channel_J, 1e-12) && sr.energy_channel_J < 0.0 &&
                    near(total_p(sr.children).z, p.momentum_kgms.z, 1e-12) &&   // still falling
                    near(sr.children[0].internal_energy_J, 0.5 * (kBodyU0 - sr.energy_channel_J), 1e-12);
    rec("K2A-03", "ONE split can book KE->U only with a 200% inconsistent child inertia; P still falling -> not an impact",
        ok, "code=" + sr.code + " inertia_defect=" + d2(idefect) + " dKE=" + d2(sr.energy_channel_J) +
        " KE " + d2(ke_parent) + " -> " + d2(ke_kids) + " Pz=" + d2(total_p(sr.children).z) +
        " U_child=" + d2(sr.children[0].internal_energy_J));
}

static void k2a04() {
    // Impact = inelastic merge with the ground (kinetic_to_internal channel),
    // then destruction = split of the merged state back into ground + debris.
    const double v = std::sqrt(2.0 * kG * kBodyH);
    const uct::State body = body_at_impact(v, 0.0);
    uct::State ground;
    ground.mass_kg = 1000.0;
    ground.inertia_kgm2 = diag3(16666.666666666664, 16666.666666666664, 16666.666666666664);
    ground.com_m = {0.0, 0.0, -5.0};
    ground.internal_energy_J = 0.0;
    ground.temperature_K = 300.0;
    ground.volume_m3 = 1000.0;

    uct::Derived db; std::string e; uct::derive(body, db, e);
    const double ke_parts = db.kinetic_J;
    const double U_before = body.internal_energy_J + ground.internal_energy_J;
    const uct::MergeResult mr = uct::merge({ground, body}, uct::Policy::AllowEnergyChannel);
    uct::Derived dm; const bool dm_ok = mr.ok && uct::derive(mr.merged, dm, e);
    const bool merge_ok = mr.ok && dm_ok && near(dm.kinetic_J, ke_parts - mr.energy_dissipated_J, 1e-9) &&
                          near(mr.merged.internal_energy_J, U_before + mr.energy_dissipated_J, 1e-9) &&
                          mr.energy_dissipated_J > 70.0 && mr.energy_dissipated_J < ke_parts;
    const char* chname = mr.channels.empty() ? "(none)" : mr.channels[0].kind.c_str();

    // destruction: split the merged state into ground + two debris halves (exact geometry)
    const uct::Vec3 mc = mr.merged.com_m;
    std::vector<uct::ChildSpec> specs;
    {
        uct::ChildSpec g; g.weight = 1000.0 / 1008.0; g.com_m = {0, 0, -5.0};
        g.inertia_kgm2 = ground.inertia_kgm2; g.volume_m3 = 1000.0; specs.push_back(g);
        auto hv = halves(1.0, {0, 0, 1.0});
        for (auto& h : hv) { h.weight = 4.0 / 1008.0; specs.push_back(h); }
    }
    (void)mc;
    const uct::SplitResult sr = uct::split(mr.merged, specs, uct::Policy::AllowEnergyChannel);
    const double ke_kids = total_ke(sr.children);
    double u_kids = 0.0; for (const auto& c : sr.children) u_kids += c.internal_energy_J;
    const double ke_ground = [&] { uct::Derived d; uct::derive(sr.children[0], d, e); return d.kinetic_J; }();
    const bool c_ke = near(ke_kids, dm.kinetic_J, 1e-9);
    const bool c_u = near(u_kids, mr.merged.internal_energy_J, 1e-9);
    const bool c_p = near(total_p(sr.children).z, mr.merged.momentum_kgms.z, 1e-9);
    const bool c_m = near(sr.children[0].mass_kg + sr.children[1].mass_kg + sr.children[2].mass_kg, 1008.0, 1e-12);
    if (!(merge_ok && sr.ok && c_ke && c_u && c_p && c_m)) {
        std::printf("DBG merge=%d sr=%d ke=%d u=%d p=%d m=%d (ke_kids=%s dm.ke=%s u_kids=%s U=%s Pz=%s/%s M=%s)\n",
                    (int)merge_ok, (int)sr.ok, (int)c_ke, (int)c_u, (int)c_p, (int)c_m,
                    d2(ke_kids).c_str(), d2(dm.kinetic_J).c_str(), d2(u_kids).c_str(),
                    d2(mr.merged.internal_energy_J).c_str(), d2(total_p(sr.children).z).c_str(),
                    d2(mr.merged.momentum_kgms.z).c_str(),
                    d2(sr.children[0].mass_kg + sr.children[1].mass_kg + sr.children[2].mass_kg).c_str());
    }
    const bool ok = merge_ok && sr.ok && c_ke && c_u && c_p && c_m &&
                    std::string(chname) == "kinetic_to_internal" && ke_kids < 1.0;
    rec("K2A-04", "impact->destruction: merge(ground,body) books kinetic_to_internal; split yields debris (2 ops, no new formula)",
        ok, "dissipated=" + d2(mr.energy_dissipated_J) + " channel=" + std::string(chname) +
        " U_merged=" + d2(mr.merged.internal_energy_J) + " split=" + sr.code +
        " KE_after_split=" + d2(ke_kids) + " (ground share " + d2(ke_ground) + ")");
}

static void k2a05() {
    // Impact = apply_exchange (momentum out, angular momentum out, KE into U),
    // then destruction = one exact split into debris.
    const double v = std::sqrt(2.0 * kG * kBodyH);
    uct::State s = body_at_impact(v, 0.0);
    uct::Derived d0; std::string e; uct::derive(s, d0, e);
    const double ke0 = d0.kinetic_J, U0 = s.internal_energy_J;
    uct::Exchange ex;
    ex.momentum_kgms = s.momentum_kgms * -1.0;
    ex.angular_momentum_kgm2s = s.angular_momentum_kgm2s * -1.0;
    ex.internal_energy_J = ke0;
    uct::Ledger led;
    std::string code;
    const bool ex_ok = uct::apply_exchange(s, ex, led, code);
    const bool state_zero = s.momentum_kgms.norm() == 0.0 && s.angular_momentum_kgm2s.norm() == 0.0 &&
                            near(s.internal_energy_J, U0 + ke0, 1e-12) && led.events == 1 &&
                            near(led.momentum_in.norm(), std::abs(body_at_impact(v, 0.0).momentum_kgms.z), 1e-12);
    const uct::SplitResult sr = uct::split(s, halves(1.0, s.com_m), uct::Policy::AllowEnergyChannel);
    double u_kids = 0.0; for (const auto& c : sr.children) u_kids += c.internal_energy_J;
    const bool ok = ex_ok && code == "ok" && state_zero && sr.ok &&
                    near(total_ke(sr.children), 0.0, 0.0) && near(u_kids, U0 + ke0, 1e-12) &&
                    near(led.energy_in_J, ke0, 1e-12);
    rec("K2A-05", "impact via apply_exchange(-P,+KE) + exact split: 2 ops, works; ledger records KE as energy_in (no conversion channel)",
        ok, "exchange=" + code + " KE_after=" + d2(total_ke(sr.children)) + " U=" + d2(u_kids) +
        " ledger: mom_in=" + d2(led.momentum_in.z) + " energy_in=" + d2(led.energy_in_J));
}

int main(int argc, char** argv) {
    const std::string out = (argc > 1) ? argv[1] : "";
    k2a01(); k2a02(); k2a03(); k2a04(); k2a05();
    std::printf("\nTOTAL %d: PASS %d FAIL %d\n", g_pass + g_fail, g_pass, g_fail);
    if (!out.empty()) {
        std::ofstream f(out);
        f << "{\n \"suite\": \"GRAND-CONVERGENCE-HAIKU-1/k2a_tests\",\n \"pass\": " << g_pass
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
