// UCT-CORE · adapter contract tests (AM, SMS, WMS, SPH, PHASE, FRACTURE)
// Build: g++ -std=c++20 -O2 -I../SOURCE uct_adapters_test.cpp -o uct_adapters_test
#include "uct_adapters.hpp"

#include <cstdio>
#include <iostream>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

using namespace uct;
using namespace uct::adapters;

static int g_pass = 0, g_fail = 0;
static std::ostringstream g_out;
static std::vector<std::string> g_recs;
static void check(bool ok, const std::string& name, const std::string& detail = "") {
    if (ok) ++g_pass; else { ++g_fail; std::cerr << "FAIL " << name << " " << detail << "\n"; }
    std::ostringstream r; r << "  {\"name\":\"" << name << "\",\"ok\":" << (ok ? "true" : "false")
          << ",\"detail\":\"" << detail << "\"}"; g_recs.push_back(r.str());
}

int main(int argc, char** argv) {
    const std::string out = argc > 1 ? argv[1] : "uct_adapters_results.json";

    // ---- AM round trip
    AmBody b;
    b.mass_kg = 2.0; b.com_m = {1, 2, 3}; b.velocity_m_s = {0.1, 0.2, 0.3}; b.omega_rad_s = {0.4, 0.1, -0.3};
    b.inertia_kgm2 = Mat3::identity() * 0.5; b.internal_energy_J = 100; b.charge_C = 5; b.volume_m3 = 0.01; b.id = 3;
    State s = am_to_state(b);
    AmBody o; ConvertResult r = am_from_state(s, o);
    check(r.ok && std::abs(o.mass_kg - 2.0) < 1e-15 && std::abs(o.charge_C - 5.0) < 1e-15 &&
          (o.omega_rad_s - b.omega_rad_s).norm() < 1e-12, "am/roundtrip", r.code);

    // ---- SMS: charge not tracked -> reported zero
    SmsBody sb; sb.mass_kg = 1.0; sb.com_m = {0, 0, 0}; sb.inertia_kgm2 = Mat3::identity(); sb.velocity_m_s = {1, 0, 0};
    State ss = sms_to_state(sb);
    check(ss.charge_C == 0.0 && validate(ss).empty(), "sms/to_state", validate(ss));

    // ---- WMS: split off 25% to a new owner
    State own = am_to_state(b); own.composition = {{1, 2.0}};
    SplitResult w = wms_split_off(own, 0.5, Vec3(1.5, 2, 3), Mat3::identity() * 0.1, 77);
    check(w.ok, "wms/split_off_ok", w.code);
    if (w.ok) {
        const Totals t = totals(w.children);
        check(std::abs(t.mass_kg - own.mass_kg) < 1e-12, "wms/mass_conserved", "");
        const Defects d = audit(own, w.children);
        check(d.mass < 1e-12 && d.charge < 1e-12 && d.momentum < 1e-9, "wms/extensive_conserved",
              "mass=" + std::to_string(d.mass) + " q=" + std::to_string(d.charge) + " p=" + std::to_string(d.momentum));
    }

    // ---- SPH: coarse-grain two grains moving towards each other
    SphParticle p1{0.01, {0, 0, 1}, {1, 0, 0}, 10.0}, p2{0.01, {0, 0, 1}, {-1, 0, 0}, 10.0};
    MergeResult mg = sph_coarse_grain({p1, p2});
    check(mg.ok, "sph/coarse_grain_ok", mg.code);
    if (mg.ok) {
        const double Ep = 20.0 + 0.5 * 0.01 * 1.0 + 0.5 * 0.01 * 1.0;
        const double Em = mg.merged.internal_energy_J + totals({mg.merged}).kinetic_J;
        check(std::abs(Ep - Em) < 1e-12, "sph/coarse_grain_energy_conserved", "Ep=" + std::to_string(Ep) + " Em=" + std::to_string(Em));
        check(mg.merged.internal_energy_J > 20.0, "sph/relative_kinetic_energy_to_internal", "");
    }

    // ---- PHASE: latent heat paid from the donor internal energy
    State donor = am_to_state(b); donor.internal_energy_J = 2e6; donor.composition = {{1, 2.0}};
    State recv; recv.mass_kg = 1.0; recv.com_m = {2, 2, 3}; recv.inertia_kgm2 = Mat3::identity() * 0.2;
    recv.internal_energy_J = 50; recv.composition = {{2, 1.0}};
    Ledger led; std::string code;
    PhaseChangeRequest q{0.5, 2.26e6, true};
    const double E_before = donor.internal_energy_J + recv.internal_energy_J + totals({donor}).kinetic_J + totals({recv}).kinetic_J;
    SplitResult pc = phase_change(donor, recv, q, led, code);
    check(pc.ok, "phase/change_ok", code);
    if (pc.ok) {
        const double E_after = donor.internal_energy_J + recv.internal_energy_J + totals({donor}).kinetic_J + totals({recv}).kinetic_J;
        check(std::abs(E_before - E_after) < 1e-6 * std::max(1.0, E_before), "phase/energy_conserved",
              "before=" + std::to_string(E_before) + " after=" + std::to_string(E_after));
        check(std::abs(donor.mass_kg + recv.mass_kg - 3.0) < 1e-12, "phase/mass_conserved", "");
        check(std::abs(donor.internal_energy_J - (0.75 * 2e6 - 0.5 * 2.26e6)) < 1e-2, "phase/latent_heat_paid_by_donor", "donorU=" + std::to_string(donor.internal_energy_J) + " expect=" + std::to_string(0.75 * 2e6 - 0.5 * 2.26e6));
    }
    // latent heat unavailable -> atomic reject
    State donor2 = am_to_state(b); donor2.internal_energy_J = 100; donor2.composition = {{1, 2.0}};
    State recv2; recv2.mass_kg = 1.0; recv2.com_m = {2, 2, 3}; recv2.inertia_kgm2 = Mat3::identity() * 0.2;
    recv2.internal_energy_J = 50; recv2.composition = {{2, 1.0}};
    const double U0 = donor2.internal_energy_J + recv2.internal_energy_J;
    SplitResult pc2 = phase_change(donor2, recv2, q, led, code);
    check(!pc2.ok && (pc2.code == "phase_latent_heat_unavailable" || pc2.code == "phase_split:insufficient_internal_energy") &&
          donor2.internal_energy_J + recv2.internal_energy_J == U0, "phase/unavailable_latent_heat_atomic", code);

    // ---- FRACTURE: halves from real mass points -> exact conservation, no double charge
    std::vector<MassPoint> pts;
    for (int ix = 0; ix < 4; ++ix) for (int iy = 0; iy < 4; ++iy) for (int iz = 0; iz < 4; ++iz)
        pts.push_back({2.0 / 64.0, Vec3(1.0 + 0.1 * ix, 2.0 + 0.1 * iy, 3.0 + 0.1 * iz)});
    State parent = from_mass_points(pts, Vec3(0.3, -0.2, 0.1), Vec3(0.4, 0.1, -0.3), 5.0, 1200.0, 0.004);
    parent.composition = {{1, 1.2}, {2, 0.8}};
    std::vector<MassPoint> l, rr;
    for (const auto& p : pts) (p.pos.x < parent.com_m.x ? l : rr).push_back(p);
    std::vector<FractureHalf> halves;
    for (auto* g : {&l, &rr}) {
        FractureHalf h; h.weight = 0.0; h.com_m = {0, 0, 0};
        double m = 0.0; Vec3 c;
        for (const auto& p : *g) { m += p.mass_kg; c += p.pos * p.mass_kg; }
        h.weight = m / parent.mass_kg; h.com_m = c / m;
        for (const auto& p : *g) h.inertia_kgm2 += parallel_axis(p.mass_kg, p.pos - h.com_m);
        halves.push_back(h);
    }
    SplitResult fr = fracture_planar(parent, halves, Policy::Strict);
    check(fr.ok, "fracture/planar_split_ok", fr.code);
    if (fr.ok) {
        const Defects d = audit(parent, fr.children);
        check(d.max() < 1e-12, "fracture/conserves_all_extensives", "max=" + std::to_string(d.max()));
        check(std::abs(fr.children[0].charge_C + fr.children[1].charge_C - parent.charge_C) < 1e-12 &&
              fr.children[0].charge_C < parent.charge_C && fr.children[1].charge_C < parent.charge_C,
              "fracture/charge_not_doubled", "");
        check(accept_transfer(parent, fr), "fracture/accept_transfer_contract", "");
    }

    std::ostringstream all;
    all << "{\n \"pass\": " << g_pass << ", \"fail\": " << g_fail << ",\n \"tests\": [\n";
    for (size_t i = 0; i < g_recs.size(); ++i) all << g_recs[i] << (i + 1 < g_recs.size() ? ",\n" : "\n");
    all << " ]\n}\n";
    std::ofstream f(out); f << all.str();
    std::cout << "adapters pass=" << g_pass << " fail=" << g_fail << "\n";
    return g_fail == 0 ? 0 : 1;
}
