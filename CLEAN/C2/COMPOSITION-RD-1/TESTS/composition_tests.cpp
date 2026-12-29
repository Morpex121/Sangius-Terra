// COMPOSITION-RD-1 · tests of the five-core composition (C++20)
#include "composition.hpp"
#include <chrono>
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
    const std::string out = argc > 1 ? argv[1] : "composition_results.json";

    // ================= 1. world build & invariants =================
    World w = make_world();
    check(uct::validate(w.body) == "", "world/body_valid_at_build", uct::validate(w.body));
    check(std::abs(world_energy(w) - (w.ts.U + thermo::ke(w.tp, w.ts) + film_kinetic(w.film))) < 1e-12,
          "world/energy_matches_thermo", N(world_energy(w) - (w.ts.U + thermo::ke(w.tp, w.ts) + film_kinetic(w.film))));

    // ================= 2. main run: 60 s at 60 fps, Vsrc = 200 V =================
    w.Vsrc = 200.0;
    w.Q_cool_offer = 100.0;        // 6 kW active cooling offered per frame -> sink block
    const double dtf = 1.0 / 60.0;
    const int NF = 3600;
    const World w0 = w;
    int frame_ok = 0, frame_bad = 0;
    double worst_frame_closure = 0.0;
    double maxT = 0.0, maxX = 0.0, maxP = 0.0;
    int bad_validate = 0;
    for (int f = 0; f < NF; ++f) {
        FrameReport r = world_frame(w, dtf);
        if (!r.ok) { ++frame_bad; continue; }
        ++frame_ok;
        worst_frame_closure = std::max(worst_frame_closure, std::abs(r.closure) / std::max(1.0, std::abs(w.ch.E_source)));
        maxT = std::max(maxT, w.ts.T); maxX = std::max(maxX, w.ts.x); maxP = std::max(maxP, thermo::pressure(w.tp, w.ts));
        if (uct::validate(w.body) != "") ++bad_validate;
    }
    check(frame_bad == 0 && frame_ok == NF, "world/all_frames_ok", "ok=" + N(frame_ok) + " bad=" + N(frame_bad));
    check(bad_validate == 0, "world/body_valid_every_frame", N(bad_validate));
    const double cl = world_closure(w0, w);
    check(std::abs(cl) < 1e-9 * std::max(1.0, std::abs(w.ch.E_source)), "world/closure_total", N(cl));
    check(worst_frame_closure < 1e-9, "world/closure_worst_frame", N(worst_frame_closure));
    check(w.ch.E_source > 0.0 && w.ch.Q_joule > 0.0, "world/electric_energy_flows", N(w.ch.E_source));
    check(w.ch.Q_env > 0.0 && w.ch.Q_to_sink > 0.0, "world/sink_receives_and_cools",
          "Qenv=" + N(w.ch.Q_env) + " Qsink=" + N(w.ch.Q_to_sink));
    check(maxT > 300.0 && maxT <= w.tp.T_max, "world/temperature_rises_in_window", N(maxT));
    check(maxX > 0.1, "world/piston_moves", N(maxX));
    check(w.ch.E_stop > 0.0 || maxX >= w.tp.x_max - 1e-9, "world/stop_channel_or_not_reached", N(w.ch.E_stop));
    check(w.ch.Q_film > 0.0, "world/film_dissipates_to_fluid", N(w.ch.Q_film));

    // ================= 3. subsystem ledgers =================
    // electric: stored + joule == source
    {
        const double lhs = em::circuit_stored(w.circ) + w.ch.Q_joule - w.ch.E_source;
        check(std::abs(lhs) < 1e-9 * std::max(1.0, w.ch.E_source), "sub/electric_ledger", N(lhs));
    }
    // film: initial KE = final KE + internal moved to the fluid
    {
        const double K0 = 0.5 * w0.film.mass_kg * (w0.film.vx * w0.film.vx + w0.film.vy * w0.film.vy);
        const double K1 = film_kinetic(w.film);
        check(std::abs((K0 - K1) - w.ch.Q_film) < 1e-9 * std::max(1.0, K0), "sub/film_energy_to_fluid",
              N((K0 - K1) - w.ch.Q_film));
    }
    // thermo: its own closure (U + piston KE) against the heat it actually received
    {
        const double dU = (w.ts.U + thermo::ke(w.tp, w.ts)) - (w0.ts.U + thermo::ke(w0.tp, w0.ts));
        const double supplied = w.ch.heater_offered - w.ch.Q_to_sink - w.ch.W_ext - w.ch.E_drag - w.ch.E_stop + w.ch.Q_stop;
        check(std::abs(dU - supplied) < 1e-9 * std::max(1.0, w.ch.heater_offered), "sub/thermo_ledger",
              N(dU - supplied));
        check(w.ch.heater_offered <= w.ch.Q_joule + w.ch.Q_film + 1e-9 * std::max(1.0, w.ch.heater_offered) &&
              w.ch.heater_offered > 0.0,
              "sub/heater_offered_from_elec_and_film",
              N(w.ch.heater_offered - (w.ch.Q_joule + w.ch.Q_film)));
    }
    // sink: internal energy + heat to env == heat received
    {
        const double lhs = w.sink.internal_energy_J + w.sink.heat_to_env_J - w.ch.Q_to_sink;
        check(std::abs(lhs) < 1e-9 * std::max(1.0, w.ch.Q_to_sink), "sub/sink_ledger", N(lhs));
        const double T_expect = w.cool.T_env + w.sink.internal_energy_J / (w.sink.mass_kg * w.sink.c_J_per_kgK);
        check(std::abs(w.sink.T - T_expect) < 1e-9 && w.sink.internal_energy_J >= 0.0,
              "sub/sink_T_from_internal_energy", N(w.sink.T - T_expect));
    }
    // uct body == thermo state (one object, no double counting)
    {
        const double e_body = uct::totals({w.body}).energy_J;
        const double e_thermo = w.ts.U + thermo::ke(w.tp, w.ts);
        check(std::abs(e_body - e_thermo) < 1e-12 * std::max(1.0, std::abs(e_thermo)), "sub/body_equals_thermo",
              N(e_body - e_thermo));
        check(std::abs(uct::totals({w.body}).mass_kg - w.tp.piston_mass) < 1e-12,
              "sub/body_mass_equals_piston", N(uct::totals({w.body}).mass_kg));
        check(std::abs(w.body.momentum_kgms.x - w.tp.piston_mass * w.ts.v) < 1e-12, "sub/body_momentum",
              N(w.body.momentum_kgms.x - w.tp.piston_mass * w.ts.v));
    }

    // ================= 4. UCT split/merge round-trip on the composed body =================
    {
        uct::State parent = w.body;
        const double Epar = uct::totals({parent}).energy_J;
        std::vector<uct::ChildSpec> specs;
        for (int k = 0; k < 2; ++k) {
            uct::ChildSpec c;
            c.weight = 0.5;
            c.com_m = parent.com_m;              // co-located: rigid field of a point body
            c.inertia_kgm2 = uct::Mat3{};
            c.volume_m3 = 0.5 * parent.volume_m3;
            specs.push_back(c);
        }
        uct::SplitResult sp = uct::split(parent, specs, uct::Policy::AllowEnergyChannel);
        const double Echildren = uct::totals(sp.children).energy_J;
        check(sp.ok && std::abs(Echildren - Epar) < 1e-9 * std::max(1.0, Epar), "uct/split_conserves_energy",
              N(Echildren - Epar) + " code=" + sp.code);
        uct::MergeResult mg = uct::merge(sp.children, uct::Policy::AllowEnergyChannel);
        const double Emerged = uct::totals({mg.merged}).energy_J;
        check(mg.ok && std::abs(Emerged - Epar) < 1e-9 * std::max(1.0, Epar), "uct/merge_conserves_energy",
              N(Emerged - Epar) + " code=" + mg.code);
        check(std::abs(mg.merged.mass_kg - parent.mass_kg) < 1e-12 &&
              (mg.merged.momentum_kgms - parent.momentum_kgms).norm() < 1e-12, "uct/merge_mass_momentum", "");
    }

    // ================= 5. determinism =================
    {
        World a = make_world(), b = make_world();
        a.Vsrc = b.Vsrc = 150.0;
        for (int f = 0; f < 600; ++f) { world_frame(a, dtf); world_frame(b, dtf); }
        check(uct::hash_state(a.body) == uct::hash_state(b.body) && a.ts.U == b.ts.U && a.circ.I == b.circ.I &&
              a.sink.internal_energy_J == b.sink.internal_energy_J && a.film.vx == b.film.vx,
              "world/bitwise_determinism", "");
    }

    // ================= 6. adaptive sub-stepping (scheduler) on a fast piston =================
    {
        World c = make_world();
        c.Vsrc = 0.0;
        c.tp.piston_drag = 0.0; c.tp.p_ext = 0.0; c.tp.x_max = 10.0;
        c.film.mass_kg = 0.0;
        c.ts = thermo::make_state(c.tp, 1.0, 0.0, 320.0, 0.2, 20.0);   // fast expansion
        sync_body(c);
        const World c0 = c;
        FrameReport r = world_frame(c, dtf);
        check(r.ok && r.substeps >= 2, "world/adaptive_substeps_fast_piston",
              "substeps=" + N(r.substeps) + " ok=" + N(r.ok));
        check(std::abs(r.closure) < 1e-9 * std::max(1.0, std::abs(c.ch.E_source)), "world/adaptive_substeps_closure",
              N(r.closure));
        check(c.frames == 1 && c.substeps >= 2, "world/substep_counters", N(c.substeps));
        (void)c0;
    }
    // a slow piston uses exactly one sub-step per frame
    {
        World c = make_world();
        c.Vsrc = 0.0; c.film.mass_kg = 0.0;
        c.ts = thermo::make_state(c.tp, 1.0, 0.0, 300.0, 0.1, 0.0);
        sync_body(c);
        FrameReport r = world_frame(c, dtf);
        check(r.ok && r.substeps == 1, "world/single_substep_when_slow", N(r.substeps));
    }
    // refusal (halving) path: a huge offered heater cannot be refused (capped), but a state
    // whose step is refused leaves the frame with ok=false and the state untouched
    {
        World c = make_world();
        c.Vsrc = 0.0; c.film.mass_kg = 0.0;
        c.ts = thermo::make_state(c.tp, 1.0, 0.0, c.tp.T_min + 1e-4, 0.2, 0.0);
        sync_body(c);
        c.ts.U = thermo::total_mass(c.ts) * c.tp.c_l * (c.tp.T_min - c.tp.T0) - 1.0;   // below the floor
        sync_body(c);
        const double U0 = c.ts.U;
        FrameReport r = world_frame(c, dtf);
        check(!r.ok && c.ts.U == U0 && c.frames == 0 && c.refused_frames == 1,
              "world/refused_frame_state_unchanged", r.reason);
    }

    // ================= 7. truly out-of-window state is refused, state untouched =================
    {
        World c = make_world();
        c.ts = thermo::make_state(c.tp, 1.0, 0.0, 100.0, 0.2, 0.0);   // below T_min
        sync_body(c);
        const double U0 = c.ts.U, x0 = c.ts.x;
        const World before = c;
        FrameReport r = world_frame(c, dtf);
        check(!r.ok && c.ts.U == U0 && c.ts.x == x0 && c.frames == 0 && c.ts.T == 100.0,
              "world/out_of_window_frame_refused", r.reason);
        (void)before;
    }

    // ================= 8. cooling-offer path: Q_cool_offer is refused at the T_min floor =================
    {
        World c = make_world();
        c.Vsrc = 0.0; c.film.mass_kg = 0.0;
        c.ts = thermo::make_state(c.tp, 1.0, 0.0, 280.0, 0.1, 0.0);
        sync_body(c);
        c.Q_cool_offer = 1e7;   // absurd cooling offered per frame: must be refused, not create energy
        const World c0 = c;
        FrameReport r = world_frame(c, dtf);
        check(r.ok && c.ch.cool_refused > 0.0 && c.ts.T >= c.tp.T_min - 1e-9, "world/cooling_floor_refused",
              "T=" + N(c.ts.T) + " refused=" + N(c.ch.cool_refused));
        check(std::abs(world_closure(c0, c)) < 1e-9 * std::max(1.0, std::abs(c.ch.E_source)), "world/cooling_floor_closure",
              N(world_closure(c0, c)));
    }

    // ================= 9. long run: 600 s at 60 fps with Vsrc=60 V, closed ledger =================
    {
        World c = make_world();
        c.Vsrc = 60.0;
        const World c0 = c;
        int okf = 0, badf = 0;
        for (int f = 0; f < 36000; ++f) {
            FrameReport r = world_frame(c, dtf);
            if (r.ok) ++okf; else ++badf;
        }
        const double cll = world_closure(c0, c);
        check(badf == 0 && std::abs(cll) < 1e-9 * std::max(1.0, std::abs(c.ch.E_source)), "world/long_run_600s_closure",
              "ok=" + N(okf) + " bad=" + N(badf) + " closure=" + N(cll));
    }

    // ================= 10. timing =================
    double frames_per_s = 0.0;
    {
        World c = make_world(); c.Vsrc = 100.0;
        const auto t0 = std::chrono::high_resolution_clock::now();
        for (int f = 0; f < 20000; ++f) world_frame(c, dtf);
        const auto t1 = std::chrono::high_resolution_clock::now();
        frames_per_s = 20000 / std::chrono::duration<double>(t1 - t0).count();
        check(frames_per_s > 1000.0, "perf/frames_per_s", N(frames_per_s));
    }

    std::ostringstream all;
    all << "{\n \"pass\": " << g_pass << ", \"fail\": " << g_fail << ",\n \"tests\": [\n";
    for (size_t i = 0; i < g_rec.size(); ++i) all << g_rec[i] << (i + 1 < g_rec.size() ? ",\n" : "\n");
    all << " ],\n \"world\": {\"E_source\":" << w.ch.E_source << ", \"Q_joule\":" << w.ch.Q_joule
        << ", \"Q_film\":" << w.ch.Q_film << ", \"Q_to_sink\":" << w.ch.Q_to_sink << ", \"Q_env\":" << w.ch.Q_env
        << ", \"W_ext\":" << w.ch.W_ext << ", \"E_drag\":" << w.ch.E_drag << ", \"E_stop\":" << w.ch.E_stop
        << ", \"heater_offered\":" << w.ch.heater_offered << ", \"heater_refused\":" << w.ch.heater_refused
        << ", \"frames\":" << w.frames << ", \"substeps\":" << w.substeps << ", \"refused\":" << w.refused
        << ", \"T_final\":" << w.ts.T << ", \"x_final\":" << w.ts.x << ", \"maxT\":" << maxT
        << ", \"maxX\":" << maxX << ", \"maxP\":" << maxP
        << ", \"world_closure\":" << cl << ", \"worst_frame_closure\":" << worst_frame_closure
        << ", \"frames_per_s\":" << frames_per_s << "}\n}\n";
    std::ofstream f(out); f << all.str();
    std::cout << "composition pass=" << g_pass << " fail=" << g_fail << "\n";
    return g_fail == 0 ? 0 : 1;
}
