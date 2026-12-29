// OPUS prototype tests · COMPOSITION-RD-2 scenarios B (destruction), D (representation), E (save/restore)
#include "scene_ops.hpp"
#include <chrono>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>
using namespace comp;
using namespace comp2;
static int g_pass = 0, g_fail = 0;
static std::vector<std::string> g_rec;
static void check(bool ok, const std::string& name, const std::string& detail = "") {
    if (ok) ++g_pass; else { ++g_fail; std::cerr << "FAIL " << name << " " << detail << "\n"; }
    std::ostringstream o; o.precision(6);
    o << "  {\"name\":\"" << name << "\",\"ok\":" << (ok ? "true" : "false") << ",\"detail\":\"" << detail << "\"}";
    g_rec.push_back(o.str());
}
static std::string N(double v) { std::ostringstream o; o.precision(6); o << v; return o.str(); }

int main(int argc, char** argv) {
    const std::string out = argc > 1 ? argv[1] : "scene_ops.json";
    const double dtf = 1.0 / 60.0;

    // ---------- scenario B: destruction of a heated, charged, rotating body ----------
    {
        World w = make_world();
        w.Vsrc = 150.0; w.Q_cool_offer = 20.0;
        for (int f = 0; f < 600; ++f) world_frame(w, dtf);      // heat it up, move the piston
        // give the body charge and spin (as a charged rotating object)
        w.body.charge_C = 3.7e-6;
        w.body.inertia_kgm2 = uct::Mat3::identity() * 0.02;
        w.body.angular_momentum_kgm2s = w.body.com_m.cross(w.body.momentum_kgms) + uct::Vec3(0, 0, 0.004);
        w.body.composition = {{1u, w.body.mass_kg}};
        const uct::State before = w.body;
        const double U_fluid = w.ts.U;

        DestructionReport r = destroy(w, {0.5, 0.3, 0.2});
        check(r.ok, "scenB/destroy_conserves", r.code);
        check(std::abs(r.mass_children - r.mass_parent) < 1e-12 * r.mass_parent, "scenB/mass", N(r.mass_children - r.mass_parent));
        check(std::abs(r.charge_children - r.charge_parent) < 1e-12, "scenB/charge", N(r.charge_children - r.charge_parent));
        check(r.P_err < 1e-12 * std::max(1.0, before.momentum_kgms.norm()), "scenB/momentum", N(r.P_err));
        check(r.L_err < 1e-12 * std::max(1.0, before.angular_momentum_kgm2s.norm()), "scenB/angular", N(r.L_err));
        check(std::abs(r.E_err) < 1e-12 * std::max(1.0, before.internal_energy_J), "scenB/energy", N(r.E_err));
        check(std::abs(r.U_err) < 1e-12 * std::max(1.0, U_fluid), "scenB/fluid_internal_energy", N(r.U_err));
        double msum = 0; for (const auto& f : r.fragments) msum += thermo::total_mass(f.fluid);
        check(std::abs(msum - thermo::total_mass(w.ts)) < 1e-12, "scenB/fluid_mass", N(msum - thermo::total_mass(w.ts)));
        // fragments keep the temperature and remain valid thermo states
        bool valid = true;
        for (const auto& f : r.fragments)
            valid = valid && std::abs(f.fluid.T - w.ts.T) < 1e-12 &&
                    f.fluid.m_l >= 0.0 && f.fluid.m_v >= 0.0 &&
                    f.fluid.T >= w.tp.T_min && f.fluid.T <= w.tp.T_max &&
                    std::abs(thermo::temperature_of(f.tp, f.fluid) - f.fluid.T) < 1e-12;
        check(valid, "scenB/fragments_are_valid_thermo_states", "");
        // a fragment can be stepped independently
        Fragment f0 = r.fragments[0];
        const double U_before = f0.fluid.U;
        thermo::StepReport sr = thermo::step(f0.tp, f0.fluid, 1e-4, 1.0, 0.0);
        check(sr.ok && f0.fluid.U > U_before, "scenB/fragment_evolves", N(f0.fluid.U - U_before));
        // merge back: mass and charge restored, dissipated KE booked to internal
        uct::MergeResult mg = merge_fragments(r.fragments);
        check(mg.ok && std::abs(mg.merged.mass_kg - before.mass_kg) < 1e-12 &&
              std::abs(mg.merged.charge_C - before.charge_C) < 1e-12, "scenB/merge_restores", mg.code);
        // energy after merge = before + Q_channel (the split channel) - dissipation
        uct::Derived d0, d1; std::string e0, e1;
        uct::derive(before, d0, e0); uct::derive(mg.merged, d1, e1);
        const double E0 = before.internal_energy_J + d0.kinetic_J;
        const double E1 = mg.merged.internal_energy_J + d1.kinetic_J;
        check(std::abs(E1 - E0) < 1e-9 * std::max(1.0, E0), "scenB/merge_energy_conserved", N(E1 - E0));
    }

    // ---------- scenario B: destruction with rotating body (off-centre fragments) ----------
    {
        World w = make_world();
        w.Vsrc = 0.0;
        w.ts = thermo::make_state(w.tp, 1.0, 0.0, 350.0, 0.2, 0.0);
        w.body.inertia_kgm2 = uct::Mat3::identity() * 0.05;
        w.body.angular_momentum_kgm2s = uct::Vec3(0, 0, 0.01);
        w.body.composition = {{1u, w.body.mass_kg}};
        sync_body(w);                                  // re-sync resets the body from thermo
        w.body.inertia_kgm2 = uct::Mat3::identity() * 0.05;
        w.body.angular_momentum_kgm2s = uct::Vec3(0, 0, 0.01);
        w.body.composition = {{1u, w.body.mass_kg}};
        DestructionReport r = destroy(w, {0.25, 0.25, 0.25, 0.25});
        check(r.ok, "scenB/rotating_destroy_conserves", r.code + " L_err=" + N(r.L_err));
        check(r.L_err < 1e-12, "scenB/rotating_angular", N(r.L_err));
    }

    // ---------- scenario D: representation change ----------
    {
        World w = make_world();
        w.Vsrc = 100.0;
        for (int f = 0; f < 300; ++f) world_frame(w, dtf);
        w.body.charge_C = 1e-6;
        RepChangeReport rr = roundtrip_am(w.body);
        check(rr.ok, "scenD/am_roundtrip_conserves", rr.code);
        // body -> AM -> 16 SPH particles -> merged: mass, momentum and energy survive, but the
        // SPH representation carries NO charge (documented adapter limitation) -> charge is lost
        RepChangeReport rr2 = roundtrip_am(w.body, 16);
        const bool mass_p_e_ok = std::abs(rr2.mass_err) < 1e-12 && rr2.P_err < 1e-12 &&
                                 std::abs(rr2.E_err) < 1e-12 * std::max(1.0, w.body.internal_energy_J);
        check(mass_p_e_ok, "scenD/am_sph_roundtrip_mass_P_E",
              N(rr2.mass_err) + "/" + N(rr2.P_err) + "/" + N(rr2.E_err));
        check(std::abs(rr2.charge_err + w.body.charge_C) < 1e-15, "scenD/sph_representation_loses_charge",
              N(rr2.charge_err));
    }

    // ---------- scenario E: save / restore ----------
    {
        World w = make_world();
        w.Vsrc = 140.0; w.Q_cool_offer = 30.0;
        for (int f = 0; f < 900; ++f) world_frame(w, dtf);
        const Snapshot snap = save_world(w);
        check(snap.valid && snap.bytes.size() > 200, "scenE/snapshot_bytes", N(double(snap.bytes.size())));
        World r;
        const bool okr = restore_world(snap, r);
        check(okr, "scenE/restore_ok", "");
        check(std::abs(world_energy(r) - world_energy(w)) == 0.0 && r.ts.U == w.ts.U &&
              r.ts.T == w.ts.T && r.circ.I == w.circ.I && r.ch.E_source == w.ch.E_source &&
              r.frames == w.frames && r.film.vx == w.film.vx,
              "scenE/restore_bitwise", N(world_energy(r) - world_energy(w)));
        // the restored world continues identically
        World a = w, b = r;
        for (int f = 0; f < 600; ++f) { world_frame(a, dtf); world_frame(b, dtf); }
        check(a.ts.U == b.ts.U && a.ts.x == b.ts.x && a.ch.Q_env == b.ch.Q_env &&
              world_energy(a) == world_energy(b), "scenE/continuation_identical", "");
        // a corrupted snapshot is rejected (checksum)
        Snapshot bad = snap;
        bad.bytes[bad.bytes.size() / 2] ^= 0xFF;
        World c;
        check(!restore_world(bad, c), "scenE/corrupted_snapshot_rejected", "");
        // a wrong version is rejected
        Snapshot badv = snap;
        badv.version = 99;
        check(!restore_world(badv, c), "scenE/wrong_version_rejected", "");
        // truncated snapshot is rejected
        Snapshot trunc = snap;
        trunc.bytes.resize(trunc.bytes.size() - 4);
        trunc.checksum = snap.checksum;
        check(!restore_world(trunc, c), "scenE/truncated_rejected", "");
        // the snapshot is stable across a save/restore/save cycle
        const Snapshot again = save_world(r);
        check(again.bytes == snap.bytes && again.checksum == snap.checksum, "scenE/snapshot_idempotent", "");
        // size of the snapshot in bytes per world
        check(snap.bytes.size() < 2048, "scenE/snapshot_compact", N(double(snap.bytes.size())));
    }

    // ---------- timing ----------
    double save_per_s = 0.0, restore_per_s = 0.0;
    {
        World w = make_world(); w.Vsrc = 100.0;
        for (int f = 0; f < 100; ++f) world_frame(w, dtf);
        const Snapshot s = save_world(w);
        const auto t0 = std::chrono::high_resolution_clock::now();
        for (int i = 0; i < 20000; ++i) { World r; restore_world(s, r); }
        const auto t1 = std::chrono::high_resolution_clock::now();
        restore_per_s = 20000 / std::chrono::duration<double>(t1 - t0).count();
        const auto t2 = std::chrono::high_resolution_clock::now();
        for (int i = 0; i < 20000; ++i) { Snapshot s2 = save_world(w); (void)s2; }
        const auto t3 = std::chrono::high_resolution_clock::now();
        save_per_s = 20000 / std::chrono::duration<double>(t3 - t2).count();
        check(restore_per_s > 1e4 && save_per_s > 1e4, "perf/save_restore_per_s",
              N(save_per_s) + " / " + N(restore_per_s));
    }

    std::ostringstream all;
    all << "{\n \"pass\": " << g_pass << ", \"fail\": " << g_fail << ",\n \"tests\": [\n";
    for (size_t i = 0; i < g_rec.size(); ++i) all << g_rec[i] << (i + 1 < g_rec.size() ? ",\n" : "\n");
    all << " ],\n \"perf\": {\"save_per_s\":" << save_per_s << ", \"restore_per_s\":" << restore_per_s << "}\n}\n";
    std::ofstream f(out); f << all.str();
    std::cout << "scene_ops pass=" << g_pass << " fail=" << g_fail << "\n";
    return g_fail == 0 ? 0 : 1;
}
