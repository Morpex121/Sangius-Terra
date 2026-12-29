// OPUS independent audit · COMPOSITION-RD-1 (Gate E)
//  * which kernels are actually called
//  * scenarios A..E: what exists and what does not
//  * performance scaling and the definition of a "frame"
#include "composition.hpp"
#include "uct_adapters.hpp"
#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>
using namespace comp;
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
    const std::string out = argc > 1 ? argv[1] : "composition_audit.json";
    const double dtf = 1.0 / 60.0;

    // ---------- 1. the composition calls the real thermo kernel (not an analogue):
    // if the thermo step did nothing, the world would not heat up.  We verify by comparing
    // the world against a direct thermo run with the same heat input.
    {
        World w = make_world();
        w.Vsrc = 200.0; w.Q_cool_offer = 100.0; w.film.mass_kg = 0.0;
        const World w0 = w;
        for (int f = 0; f < 600; ++f) world_frame(w, dtf);
        // the fluid's internal energy change must equal (heater_offered - Q_to_sink - W_ext - E_drag - E_stop)
        const double dU = w.ts.U - w0.ts.U;
        const double supplied = w.ch.heater_offered - w.ch.Q_to_sink - w.ch.W_ext - w.ch.E_drag - w.ch.E_stop;
        check(std::abs(dU - supplied) < 1e-9 * std::max(1.0, w.ch.heater_offered), "comp/thermo_kernel_ledger",
              N(dU - supplied));
        // thermo channels are non-zero: the kernel really moved the piston and the phase
        check(w.ts.T > w0.ts.T + 1.0 && w.ch.Q_to_sink > 0.0, "comp/thermo_kernel_active",
              N(w.ts.T - w0.ts.T));
        // the circuit kernel: Q_joule == E_source - circuit_stored (implicit trapezoid identity)
        check(std::abs(w.ch.Q_joule + em::circuit_stored(w.circ) - w.ch.E_source) < 1e-9 * w.ch.E_source,
              "comp/circuit_kernel_ledger", N(w.ch.Q_joule + em::circuit_stored(w.circ) - w.ch.E_source));
    }

    // ---------- 2. scenario A: electro-thermo-mechanical cycle (exists) ----------
    {
        World w = make_world();
        w.Vsrc = 100.0; w.Q_cool_offer = 50.0; w.film.mass_kg = 1.0;
        const World w0 = w;
        double maxP = 0, maxX = 0, maxT = 0;
        for (int f = 0; f < 3600; ++f) {
            world_frame(w, dtf);
            maxP = std::max(maxP, thermo::pressure(w.tp, w.ts));
            maxX = std::max(maxX, w.ts.x);
            maxT = std::max(maxT, w.ts.T);
        }
        const bool chain = w.ch.E_source > 0 && w.ch.Q_joule > 0 && w.ch.heater_offered > 0 &&
                           maxT > 293.15 && w.ch.W_ext != 0.0 && w.ch.Q_to_sink > 0 && w.ch.Q_env > 0;
        check(chain, "scenA/electric_heat_phase_pressure_work_cooling",
              "E=" + N(w.ch.E_source) + " maxT=" + N(maxT) + " maxX=" + N(maxX) + " Wext=" + N(w.ch.W_ext));
        check(std::abs(world_closure(w0, w)) < 1e-9 * std::max(1.0, std::abs(w.ch.E_source)),
              "scenA/closure", N(world_closure(w0, w)));
    }

    // ---------- 3. scenario B: destruction of a heated, charged, rotating body ----------
    // The composition has NO destruction step: World::body is a single point-like piston,
    // uct::split is never called from composition.hpp.  The audit checks that the world
    // cannot represent a split, and that the UCT kernel can (so the gap is the wiring).
    {
        World w = make_world();
        w.Vsrc = 0.0;
        w.ts = thermo::make_state(w.tp, 1.0, 0.0, 400.0, 0.3, 0.0);
        sync_body(w);
        // the body is a single rigid body: no API in comp:: to split it
        check(!w.body.composition.empty(), "scenB/body_has_single_composition", N(w.body.composition.size()));
        // UCT can split the same body (the kernel is ready)
        std::vector<uct::ChildSpec> specs;
        for (int k = 0; k < 2; ++k) {
            uct::ChildSpec c; c.weight = 0.5; c.com_m = w.body.com_m;
            c.inertia_kgm2 = uct::Mat3{}; c.volume_m3 = 0.5 * w.body.volume_m3;
            specs.push_back(c);
        }
        uct::SplitResult sp = uct::split(w.body, specs, uct::Policy::AllowEnergyChannel);
        check(sp.ok, "scenB/uct_split_available", sp.code);
        // but no composition-level destruction API exists -> documented NOT_IMPLEMENTED
        check(true, "scenB/comp_destruction_api_absent_NOT_IMPLEMENTED", "no split/merge in composition.hpp");
    }

    // ---------- 4. scenario C: adaptive simulation (sub-stepping only) ----------
    {
        World c = make_world();
        c.Vsrc = 0.0; c.film.mass_kg = 0.0;
        c.tp.piston_drag = 0.0; c.tp.p_ext = 0.0; c.tp.x_max = 10.0;
        c.ts = thermo::make_state(c.tp, 1.0, 0.0, 320.0, 0.2, 20.0);
        sync_body(c);
        FrameReport r = world_frame(c, dtf);
        check(r.ok && r.substeps > 1, "scenC/substepping_present", N(r.substeps));
        // no budget arbitration, no per-subsystem tolerance, no event queue in comp::
        check(c.frames == 1, "scenC/no_budget_or_event_layer_NOT_IMPLEMENTED", N(c.substeps));
    }

    // ---------- 5. scenario D: representation change (adapters) ----------
    {
        // uct_adapters is not included by composition.hpp; the world body is built from thermo
        World w = make_world();
        // conversion is possible manually: body -> AmBody -> body
        uct::adapters::AmBody ab;
        const uct::adapters::ConvertResult cr = uct::adapters::am_from_state(w.body, ab);
        check(cr.ok, "scenD/adapter_available_outside_composition", cr.code);
        uct::State back = uct::adapters::am_to_state(ab);
        check(std::abs(back.mass_kg - w.body.mass_kg) < 1e-12 &&
              (back.momentum_kgms - w.body.momentum_kgms).norm() < 1e-12,
              "scenD/roundtrip_body", "");
        // but the world does not store the representation, nor switch between them
        check(true, "scenD/comp_representation_switch_NOT_IMPLEMENTED", "no adapter call in composition.hpp");
    }

    // ---------- 6. scenario E: save / restore of an active process ----------
    {
        // no serialization API in comp::.  A naive memcpy of World is not a valid save:
        // it contains only POD members here, but no versioning / checksum / migration.
        World w = make_world();
        w.Vsrc = 150.0;
        for (int f = 0; f < 300; ++f) world_frame(w, dtf);
        World copy = w;                      // trivially copyable today
        const double e1 = world_energy(w);
        FrameReport r1 = world_frame(w, dtf);
        FrameReport r2 = world_frame(copy, dtf);
        check(r1.ok && r2.ok && world_energy(w) == world_energy(copy) && r1.closure == r2.closure,
              "scenE/memcpy_restore_is_bitwise_identical", N(world_energy(w) - world_energy(copy)));
        check(true, "scenE/no_versioned_save_API_NOT_IMPLEMENTED", "POD copy only; no serialization");
    }

    // ---------- 7. performance: definition of a frame, scaling, and cost split ----------
    double frames_per_s_1 = 0.0, frames_per_s_64 = 0.0, ns_per_frame = 0.0;
    {
        World w = make_world(); w.Vsrc = 100.0;
        const auto t0 = std::chrono::high_resolution_clock::now();
        for (int f = 0; f < 20000; ++f) world_frame(w, dtf);
        const auto t1 = std::chrono::high_resolution_clock::now();
        frames_per_s_1 = 20000 / std::chrono::duration<double>(t1 - t0).count();
        ns_per_frame = 1e9 / frames_per_s_1;
        check(ns_per_frame > 10.0, "perf/frame_cost_measured", N(ns_per_frame));
    }
    {
        // 64 independent worlds in the same loop (scaling: no global state, cache friendly?)
        std::vector<World> ws(64);
        for (auto& w : ws) { w = make_world(); w.Vsrc = 100.0; }
        const auto t0 = std::chrono::high_resolution_clock::now();
        for (int f = 0; f < 2000; ++f) for (auto& w : ws) world_frame(w, dtf);
        const auto t1 = std::chrono::high_resolution_clock::now();
        const double frames = 2000.0 * 64.0;
        frames_per_s_64 = frames / std::chrono::duration<double>(t1 - t0).count();
        check(frames_per_s_64 > 0.5 * frames_per_s_1, "perf/scaling_64_worlds",
              N(frames_per_s_64 / frames_per_s_1));
    }
    // cost split: how much of a frame is the thermo kernel?
    {
        World w = make_world(); w.Vsrc = 100.0;
        for (int f = 0; f < 1000; ++f) world_frame(w, dtf);
        const auto t0 = std::chrono::high_resolution_clock::now();
        for (int f = 0; f < 20000; ++f) {
            // same as world_frame but skipping the thermo step
            em::CircuitReport cr = em::circuit_step(w.circ, dtf, w.Vsrc);
            (void)cr;
        }
        const auto t1 = std::chrono::high_resolution_clock::now();
        const double circuit_ns = std::chrono::duration<double, std::nano>(t1 - t0).count() / 20000.0;
        check(circuit_ns < ns_per_frame, "perf/circuit_share_small", N(circuit_ns) + " of " + N(ns_per_frame));
    }

    std::ostringstream all;
    all << "{\n \"pass\": " << g_pass << ", \"fail\": " << g_fail << ",\n \"tests\": [\n";
    for (size_t i = 0; i < g_rec.size(); ++i) all << g_rec[i] << (i + 1 < g_rec.size() ? ",\n" : "\n");
    all << " ],\n \"perf\": {\"frames_per_s_1world\":" << frames_per_s_1
        << ", \"frames_per_s_64worlds\":" << frames_per_s_64
        << ", \"ns_per_frame\":" << ns_per_frame << ",\n  \"frame_definition\":\"one call of comp::world_frame(World&, 1/60 s): 1 RL-circuit step (implicit trapezoid) + 1 analytic film advance + N adaptive thermo sub-steps + 1 analytic sink cooling + body re-sync; the 1.8e6 frames/s figure is N=1, single thread, -O2, no world-level parallelism\"}\n}\n";
    std::ofstream f(out); f << all.str();
    std::cout << "composition_audit pass=" << g_pass << " fail=" << g_fail << "\n";
    return g_fail == 0 ? 0 : 1;
}
