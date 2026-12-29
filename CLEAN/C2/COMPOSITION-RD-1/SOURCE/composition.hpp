// COMPOSITION-RD-1 · composition of the five campaign cores into one conserved world
// (C++20, header-only).
//
//   UCT-CORE          : rigid body state (mass, momentum, angular momentum, inertia, U)
//   THERMO            : water/steam/piston loop (fluid U, piston KE, explicit channels)
//   ELECTROMAGNETIC   : RLC circuit (Joule heat -> fluid heater)
//   ANALYTIC-ADVANCE  : exact film decay (KE -> internal) and Newton cooling of the sink
//   SCHEDULER (model) : adaptive sub-stepping of the thermo step inside one frame
//
// World energy  E = uct_total(body) + circuit_stored + sink_internal + film_internal + film_KE
// (the body IS the thermo system: internal = fluid U, kinetic = piston KE, mass = piston + fluid).
//
// Explicit channels of the world (cumulative, signed):
//   E_source     circuit source work (IN)
//   Q_joule      circuit Joule heat -> fluid heater   (internal transfer, cancels)
//   Q_film       film internal -> fluid heater        (internal transfer, cancels)
//   Q_to_sink    fluid -> sink block                  (internal transfer, cancels)
//   Q_env        sink block -> environment            (OUT, via analytic Newton cooling)
//   W_ext, E_drag, E_stop  thermo losses to the atmosphere / rail / frame (OUT, signed)
//   Q_stop       stop heat returned to the fluid (IN, internal; 0 unless stop_heat_to_fluid)
//
// WORLD CLOSURE:
//   (E - E0) = E_source - Q_env - W_ext - E_drag - E_stop   (+ Q_stop if stop_heat_to_fluid)
//
// CLOUD-LAB-CAMPAIGN-2.  No production code is modified.
#pragma once

#include "uct.hpp"
#include "analytic_advance.hpp"
#include "thermo_cycle.hpp"
#include "em_core.hpp"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace comp {

struct Channels {
    double E_source = 0.0;        // circuit source -> world (IN)
    double Q_joule = 0.0;         // circuit -> fluid (internal transfer)
    double Q_film = 0.0;          // film internal -> fluid (internal transfer)
    double Q_to_sink = 0.0;       // fluid -> sink block (internal transfer)
    double Q_env = 0.0;           // sink block -> environment (OUT)
    double W_ext = 0.0;           // thermo: work against atmosphere (OUT, signed)
    double E_drag = 0.0;          // thermo: viscous rail loss (OUT)
    double E_stop = 0.0;          // thermo: stop-frame loss (OUT)
    double Q_stop = 0.0;          // thermo: stop heat returned to fluid (IN, internal)
    double heater_offered = 0.0;  // heat offered to the fluid by the heater
    double heater_refused = 0.0;  // heat refused by the T_max guard (not energy)
    double cool_offered = 0.0;
    double cool_refused = 0.0;
};

struct World {
    // --- UCT body: the thermo system seen as a rigid body (piston + fluid at rest in the frame)
    uct::State body;

    // --- THERMO fluid/piston
    thermo::Params tp;
    thermo::State ts;

    // --- ELECTROMAGNETIC: series RLC driven by Vsrc
    em::Circuit circ;
    double Vsrc = 0.0;

    // --- ANALYTIC-ADVANCE: cooler/sink block (Newton cooling) and a sliding film
    aa::ThermalState sink;
    aa::NewtonCooling cool;
    aa::FilmState film;
    aa::ViscousFilm film_op;

    // --- channels and diagnostics
    Channels ch;
    double T_sink_ref = 293.15;
    unsigned long long frames = 0;
    unsigned long long substeps = 0;
    unsigned long long refused = 0;
    unsigned long long refused_frames = 0;
    unsigned long long sink_refused = 0;

    // per-frame driving input
    double Q_cool_offer = 0.0;   // J per frame offered to the thermo cooler
};

// ------------------------------------------------------------------ sync UCT body <-> thermo
inline void sync_body(World& w) {
    // the rigid body is the PISTON (the fluid is at rest in the lab frame and carries no
    // momentum); its internal energy is the fluid internal energy (one ledger, no double count)
    w.body.mass_kg = w.tp.piston_mass;
    w.body.com_m = uct::Vec3(w.ts.x, 0.0, 0.0);
    w.body.momentum_kgms = uct::Vec3(w.tp.piston_mass * w.ts.v, 0.0, 0.0);
    w.body.angular_momentum_kgm2s = w.body.com_m.cross(w.body.momentum_kgms);
    w.body.inertia_kgm2 = uct::Mat3{};   // point-like along the motion (no spin)
    w.body.internal_energy_J = w.ts.U;
    w.body.volume_m3 = thermo::volume(w.tp, w.ts);
    w.body.temperature_K = w.ts.T;
    w.body.composition = {{1u, w.tp.piston_mass}};
}

// ------------------------------------------------------------------ energy of the whole world
inline double film_kinetic(const aa::FilmState& f) {
    return 0.5 * f.mass_kg * (f.vx * f.vx + f.vy * f.vy);
}

inline double world_energy(const World& w) {
    std::vector<uct::State> parts{w.body};
    const uct::Totals t = uct::totals(parts);
    return t.energy_J + em::circuit_stored(w.circ) + w.sink.internal_energy_J +
           w.film.internal_energy_J + film_kinetic(w.film);
}

// world closure residual over [w0, w]:
//   (E - E0) - (E_source - Q_env - W_ext - E_drag - E_stop + Q_stop)
inline double world_closure(const World& w0, const World& w) {
    const double dE = world_energy(w) - world_energy(w0);
    const double supplied = (w.ch.E_source - w0.ch.E_source) - (w.ch.Q_env - w0.ch.Q_env)
                          - (w.ch.W_ext - w0.ch.W_ext) - (w.ch.E_drag - w0.ch.E_drag)
                          - (w.ch.E_stop - w0.ch.E_stop) + (w.ch.Q_stop - w0.ch.Q_stop);
    return dE - supplied;
}

// ------------------------------------------------------------------ frame step
struct FrameReport {
    bool ok = true;
    std::string reason;
    int substeps = 0;
    double closure = 0.0;          // world closure over this frame
    double closure_abs = 0.0;
};

// One world frame of length dt_frame:
//   1. circuit step (RLC, implicit trapezoid) -> Joule heat goes to the fluid heater
//   2. film advance (analytic) -> its internal gain goes to the fluid heater
//   3. thermo step with adaptive sub-stepping (halving on refusal), heat from 1+2
//   4. fluid Q_out goes to the sink block; the sink cools to the environment analytically
//   5. UCT body re-synced from the thermo state (one body, no double counting)
inline FrameReport world_frame(World& w, double dt_frame) {
    FrameReport rep;
    if (!(dt_frame > 0.0)) { rep.ok = false; rep.reason = "bad_dt"; return rep; }
    const World w0 = w;

    // ---- 1. electric circuit -> Joule heat
    em::CircuitReport cr = em::circuit_step(w.circ, dt_frame, w.Vsrc);
    if (!cr.ok) { rep.ok = false; rep.reason = "circuit"; return rep; }
    w.ch.E_source += cr.dE_source;
    w.ch.Q_joule += cr.dE_joule;
    double Q_heat_frame = cr.dE_joule;

    // ---- 2. film: analytic decay; its internal gain is handed to the fluid heater
    if (w.film.mass_kg > 0.0) {
        aa::StepReport fr = aa::advance(w.film_op, w.film, dt_frame, 1e-12);
        if (fr.applied) {
            const double qf = w.film.internal_energy_J;
            w.film.internal_energy_J = 0.0;
            w.ch.Q_film += qf;
            Q_heat_frame += qf;
        }
    }

    // ---- 3. thermo with adaptive sub-stepping
    // step limit (scheduler model): the piston may travel at most 2 % of x per sub-step,
    // and the sub-step is halved further if the thermo refuses it
    const double Qc_frame = w.Q_cool_offer;
    double h_cfl = dt_frame;
    {
        const double speed = std::abs(w.ts.v);
        if (speed > 1e-12) h_cfl = std::min(h_cfl, 0.02 * std::max(w.ts.x, 1e-6) / speed);
        h_cfl = std::max(h_cfl, dt_frame / 4096.0);
    }
    double remaining = dt_frame, h = h_cfl;
    int guard = 0;
    while (remaining > 1e-12 * dt_frame && guard++ < 200000) {
        h = std::min({h, remaining, h_cfl});
        const double frac = h / dt_frame;
        thermo::StepReport r = thermo::step(w.tp, w.ts, h, Q_heat_frame * frac, Qc_frame * frac);
        if (r.ok) {
            w.ch.heater_offered += Q_heat_frame * frac;
            w.ch.heater_refused += r.Q_rejected_hi;
            w.ch.cool_offered += Qc_frame * frac;
            w.ch.cool_refused += r.Q_rejected_lo;
            w.ch.W_ext += r.W_ext;
            w.ch.E_drag += r.E_drag;
            w.ch.E_stop += r.E_stop;
            w.ch.Q_stop += r.Q_stop;
            w.sink.internal_energy_J += r.Q_out;      // fluid -> sink block
            w.ch.Q_to_sink += r.Q_out;
            remaining -= h;
            rep.substeps += 1;
            w.substeps += 1;
        } else {
            w.refused += 1;
            h *= 0.5;
            if (h < 1e-12 * dt_frame) break;
        }
    }
    if (remaining > 1e-12 * dt_frame) {
        rep.ok = false; rep.reason = "thermo_stuck"; w.refused_frames++; return rep;
    }

    // ---- 4. sink block: temperature from its internal energy, then analytic cooling
    if (w.sink.mass_kg > 0.0 && w.sink.c_J_per_kgK > 0.0) {
        w.sink.T = w.T_sink_ref + w.sink.internal_energy_J / (w.sink.mass_kg * w.sink.c_J_per_kgK);
        if (w.sink.T > w.cool.T_min && w.sink.T < w.cool.T_max) {
            aa::StepReport sr = aa::advance(w.cool, w.sink, dt_frame, 1e-12);
            if (sr.applied) w.ch.Q_env = w.sink.heat_to_env_J;
        } else {
            w.sink_refused++;
        }
    }

    // ---- 5. UCT body re-synced from the thermo state
    sync_body(w);
    w.frames++;

    rep.closure = world_closure(w0, w);
    rep.closure_abs = std::abs(rep.closure);
    return rep;
}

// ------------------------------------------------------------------ world builder
inline World make_world() {
    World w;
    // thermo: 1 kg of water, piston of 10 kg, area 0.01 m^2, drag 200 N s/m
    w.tp.piston_mass = 10.0; w.tp.piston_area = 0.01; w.tp.p_ext = 101325.0;
    w.tp.piston_drag = 200.0; w.tp.x_min = 0.01; w.tp.x_max = 2.0;
    w.ts = thermo::make_state(w.tp, 1.0, 0.0, 293.15, 0.1, 0.0);

    // electric: series RL (no capacitor), slow enough for the 60 Hz frame
    w.circ.R = 2.0; w.circ.L = 1e-3; w.circ.C = 0.0;
    w.circ.q = 0.0; w.circ.I = 0.0;
    w.Vsrc = 0.0;

    // sink: 5 kg water-equivalent block at the reference temperature
    w.sink.mass_kg = 5.0; w.sink.c_J_per_kgK = 4180.0;
    w.sink.internal_energy_J = 0.0; w.sink.heat_to_env_J = 0.0; w.sink.T = 293.15;
    w.cool.k = 1e-3; w.cool.T_env = 293.15; w.cool.T_min = 273.15; w.cool.T_max = 373.15;

    // film: 1 kg slider at 1 m/s, viscous decay gamma = 0.5 1/s
    w.film.mass_kg = 1.0; w.film.vx = 1.0; w.film.vy = 0.0; w.film.x = 0.0; w.film.y = 0.0;
    w.film.internal_energy_J = 0.0;
    w.film_op.gamma = 0.5; w.film_op.v_cutoff = 10.0;

    w.T_sink_ref = 293.15;
    sync_body(w);
    return w;
}

}  // namespace comp
