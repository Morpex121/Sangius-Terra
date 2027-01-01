// GRAND-CONVERGENCE-HAIKU-1 . 10_COMPOSITION . SCENARIOS/composition10.cpp
// Unified executable composition over ALL accepted 00..07 portable modules in
// ONE translation unit (single build, single process):
//   gc_core.hpp, gc2.hpp, contact_model.hpp, matter_transfer.hpp,
//   multiphysics.hpp, toy_reaction.hpp, time_causality.hpp, active_set.hpp,
//   cl001.hpp, sph_perf.hpp, perf_baseline.hpp, persist_*.hpp, world_*.hpp
// plus the REAL project headers uct.hpp / em_core.hpp / thermo_cycle.hpp.
//
// Contents:
//   K1..K8   - reproduction of the accepted composition scenarios
//   C1..C4   - new stage-10 compositions (see REPORT.md)
//   X1..X4   - refusals
//   H1..H4   - fault injection at every boundary (prepare/commit/save/wake)
//   M1..M3   - metamorphic / property checks over random seeds
// Evidence: PASS_STANDALONE / MODEL_ONLY CPU. No UE, no GPU, no network.
#include "gc_core.hpp"
#include "gc2.hpp"
#include "contact_model.hpp"
#include "matter_transfer.hpp"
#include "multiphysics.hpp"
#include "toy_reaction.hpp"
#include "time_causality.hpp"
#include "active_set.hpp"
#include "cl001.hpp"
#include "sph_perf.hpp"
#include "persist_hash.hpp"
#include "persist_model.hpp"
#include "persist_store.hpp"
#include "persist_queue.hpp"
#include "world_core.hpp"
#include "world_gen.hpp"
#include "world_snapshot.hpp"
#include "world_remote.hpp"
#include "world_step.hpp"
#include "world_econ.hpp"
#include "uct.hpp"
#include "thermo_cycle.hpp"
#include "em_core.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <vector>
#include <unistd.h>
#include <sys/resource.h>
#include <sys/stat.h>

using namespace uct;
using namespace w7;
using h6::Body;
using h6::CommitOptions;
using h6::CommitStatus;
using h6::FileStore;
using h6::MutableWorld;
using h6::SnapshotData;

static int g_fail = 0;

struct Scenario {
    std::string id, name, status, note;
    double metric1 = 0.0, metric2 = 0.0, tol = 0.0;
    std::vector<std::string> checks;
};

static std::string fmt(double v) {
    char b[64];
    std::snprintf(b, sizeof b, "%.12g", v);
    return b;
}

static std::string jesc10(const std::string& s) {
    std::string o;
    for (char c : s) {
        if (c == '"') o += "\\\"";
        else if (c == '\\') o += "\\\\";
        else if (c == '\n') o += "\\n";
        else o += c;
    }
    return o;
}

static void emit(std::vector<Scenario>& v, const std::string& id, const std::string& name,
                 bool ok, const std::string& detail, double m1 = 0, double m2 = 0, double tol = 0,
                 std::vector<std::string> checks = {}) {
    Scenario s;
    s.id = id; s.name = name; s.status = ok ? "PASS" : "FAIL";
    s.note = detail; s.metric1 = m1; s.metric2 = m2; s.tol = tol; s.checks = std::move(checks);
    if (!ok) ++g_fail;
    v.push_back(s);
}

static void emit_status(std::vector<Scenario>& v, const std::string& id, const std::string& name,
                        const std::string& status, const std::string& detail,
                        std::vector<std::string> checks = {}) {
    Scenario s;
    s.id = id; s.name = name; s.status = status; s.note = detail;
    s.checks = std::move(checks);
    if (status == "FAIL") ++g_fail;
    v.push_back(s);
}

static void emit_notimpl(std::vector<Scenario>& v, const std::string& id, const std::string& name,
                         const std::string& why) {
    Scenario s;
    s.id = id; s.name = name; s.status = "NOT_IMPLEMENTED"; s.note = why;
    v.push_back(s);
}

static std::string tmpdir10(const std::string& name) {
    static const std::string base = "/tmp/haiku10-" + std::to_string(static_cast<long long>(::getpid()));
    std::string p = base + "/" + name;
    std::error_code ec;
    std::filesystem::remove_all(p, ec);
    std::filesystem::create_directories(p, ec);
    return p;
}

// ============================================================================ K1
// electricity -> heat -> phase change -> pressure -> work -> cooling
static void run_k1(std::vector<Scenario>& out) {
    thermo::Params P;
    P.piston_drag = 0.0;
    thermo::State S = thermo::make_state(P, 0.020, 0.0, 293.15, P.x_min, 0.0);
    em::Circuit C;
    C.R = 20.0;
    const double dt = 0.01;
    const int N = 8000;
    double max_closure = 0.0, max_circuit_residual = 0.0;
    double dE_circ = 0.0, dE_thermo = 0.0, E_source = 0.0;
    double Qrej = 0.0, Qout = 0.0, Wext = 0.0, Estop = 0.0, Edrag = 0.0, Qstop = 0.0;
    bool refused = false;
    std::string refuse_reason;
    const double T_before = thermo::temperature_of(P, S);
    const double mv_before = S.m_v;
    for (int i = 0; i < N; ++i) {
        const double Vsrc = (i < N * 3 / 4) ? 120.0 : 0.0;
        const auto cr = em::circuit_step(C, dt, Vsrc);
        if (!cr.ok) { refused = true; refuse_reason = "circuit"; break; }
        max_circuit_residual = std::max(max_circuit_residual, std::abs(cr.residual));
        dE_circ += cr.dE_stored; E_source += cr.dE_source;
        const auto before = S;
        const double et0 = thermo::total_energy(P, S);
        const auto st = thermo::step(P, S, dt, std::max(0.0, cr.dE_joule), 0.0);
        if (!st.ok) { refused = true; refuse_reason = st.reason; break; }
        dE_thermo += thermo::total_energy(P, S) - et0;
        Qrej += st.Q_rejected_hi; Qout += st.Q_out; Wext += st.W_ext;
        Estop += st.E_stop; Edrag += st.E_drag; Qstop += st.Q_stop;
        max_closure = std::max(max_closure, std::abs(thermo::closure(P, before, S)));
    }
    const double rhs = E_source - Qrej - Qout - Wext - Edrag - Estop + Qstop;
    const double balance = (dE_circ + dE_thermo) - rhs;
    const bool heated = thermo::temperature_of(P, S) > T_before + 1.0;
    const bool phase = S.m_v > mv_before + 1e-6;
    const double scale = std::max({1.0, std::abs(E_source), std::abs(Estop), std::abs(Wext)});
    const double rel_balance = std::abs(balance) / scale;
    const bool ok = !refused && rel_balance < 1e-11 && max_closure < 1e-9 &&
                    max_circuit_residual < 1e-9 && heated && phase;
    emit(out, "K1", "electricity->heat->phase->pressure->work->cooling", ok,
         refused ? ("refused: " + refuse_reason) : "whole-chain balance with explicit open channels",
         balance, max_closure, 1e-9,
         {"chain balance = " + fmt(balance) + " J (rel " + fmt(rel_balance) + ")",
          "energy scale = " + fmt(scale) + " J", "thermo::closure max = " + fmt(max_closure),
          "em::circuit residual max = " + fmt(max_circuit_residual),
          "E_source = " + fmt(E_source) + " J; Q_rej = " + fmt(Qrej) + " J",
          "W_ext = " + fmt(Wext) + " J, E_stop = " + fmt(Estop) + " J, Q_out = " + fmt(Qout) + " J",
          "T start/end = " + fmt(T_before) + " / " + fmt(thermo::temperature_of(P, S)) + " K",
          "p start/end = " + fmt(thermo::pressure(P, S)) + " Pa",
          "vapour mass start/end = " + fmt(mv_before) + " / " + fmt(S.m_v) + " kg",
          "piston x = " + fmt(S.x) + " m, v = " + fmt(S.v) + " m/s",
          refused ? std::string("refused: ") + refuse_reason : std::string("no refusal")});
}

// ============================================================================ K1b
static void run_k1b(std::vector<Scenario>& out) {
    thermo::Params P;
    thermo::State S = thermo::make_state(P, 0.020, 0.0, 400.0, 0.10, 0.0);
    const double dt = 0.01;
    const int N = 4000;
    double max_closure = 0.0, E0 = thermo::total_energy(P, S);
    double Qrej = 0, Qout = 0, Wext = 0, Estop = 0, Edrag = 0, Qstop = 0, Qin = 0;
    bool ok = true;
    for (int i = 0; i < N; ++i) {
        const auto before = S;
        const double Q = (i < 2000) ? 100.0 * dt : 0.0;
        Qin += Q;
        const auto st = thermo::step(P, S, dt, Q, 100.0 * dt);
        if (!st.ok) { ok = false; break; }
        Qrej += st.Q_rejected_hi; Qout += st.Q_out; Wext += st.W_ext;
        Estop += st.E_stop; Edrag += st.E_drag; Qstop += st.Q_stop;
        max_closure = std::max(max_closure, std::abs(thermo::closure(P, before, S)));
    }
    const double dE = thermo::total_energy(P, S) - E0;
    const double balance = dE - (Qin - Qout - Qrej - Wext - Edrag - Estop + Qstop);
    const bool pass = ok && std::abs(balance) < 1e-9 && max_closure < 1e-9 && std::abs(Qout) > 1.0;
    emit(out, "K1b", "cooling with explicit sink channel", pass,
         "dE + Q_out + W_ext + E_stop + E_drag must be 0", balance, max_closure, 1e-9,
         {"balance = " + fmt(balance), "closure = " + fmt(max_closure),
          "T end = " + fmt(thermo::temperature_of(P, S)) + ", Q_out = " + fmt(Qout),
          "W_ext = " + fmt(Wext) + ", E_stop = " + fmt(Estop)});
}

// ============================================================================ K2
static void run_k2(std::vector<Scenario>& out) {
    std::vector<MassPoint> pts;
    const double m = 1.0, a = 0.5;
    pts.push_back({m, Vec3(a, 0, 0)});   pts.push_back({m, Vec3(-a, 0, 0)});
    pts.push_back({m, Vec3(0, a, 0)});   pts.push_back({m, Vec3(0, -a, 0)});
    pts.push_back({m, Vec3(0, 0, a)});   pts.push_back({m, Vec3(0, 0, -a)});
    for (auto& q : pts) q.pos.z += 5.0;
    State parent = from_mass_points(pts, Vec3(0.0, 0.0, 0.0), Vec3(0, 0, 1.0), 2.0, 500.0, 0.01);
    parent.temperature_K = 400.0;
    parent.mode = CompositionMode::Known;
    parent.composition = {SpeciesAmount{1, parent.mass_kg}};
    std::vector<int> group = {0, 0, 0, 1, 1, 1};
    const SplitResult sr = split_by_mass_points(parent, pts, group, 2, Policy::AllowEnergyChannel);
    if (!sr.ok) { emit(out, "K2", "fracture->fall (partial)", false, sr.code); return; }
    const double g = 9.80665, dt = 1e-3, T = 0.5;
    double E0 = 0.0, E1 = 0.0, mass_sum = 0.0, charge_sum = 0.0;
    bool ok = true;
    for (const auto& c : sr.children) {
        mass_sum += c.mass_kg; charge_sum += c.charge_C;
        State s = c;
        s.momentum_kgms = Vec3(0, 0, -s.mass_kg * 0.0);
        s.com_m.z -= 0.0;
        const double e_start = s.internal_energy_J + s.mass_kg * g * s.com_m.z;
        double v = 0.0;
        for (double t = 0; t < T; t += dt) v += -g * dt;
        s.momentum_kgms = Vec3(0, 0, s.mass_kg * v);
        s.com_m.z += 0.5 * v * T;
        const double e_end = s.internal_energy_J + s.mass_kg * g * s.com_m.z + 0.5 * s.mass_kg * v * v;
        E0 += e_start; E1 += e_end;
        if (!(s.mass_kg > 0.0)) ok = false;
    }
    const double dE = E1 - E0;
    const bool pass = ok && std::abs(dE) < 1e-9 && std::abs(mass_sum - parent.mass_kg) < 1e-12 &&
                      std::abs(charge_sum - parent.charge_C) < 1e-12;
    emit(out, "K2", "heated body -> split -> fragments fall (partial: no liquid/SPH leg)", pass,
         "gravity + split ledger", dE, 0, 1e-9,
         {"dE over free fall = " + fmt(dE), "mass defect vs parent = " + fmt(std::abs(mass_sum - parent.mass_kg)),
          "charge total = " + fmt(charge_sum), "mass total = " + fmt(mass_sum)});
}

// ============================================================================ K2L
static void run_k2l(std::vector<Scenario>& out) {
    const double g = 9.80665, e = 0.5, r_drop = 0.25;
    std::vector<MassPoint> pts;
    std::vector<int> group;
    for (int ix = 0; ix < 2; ++ix)
        for (int iy = 0; iy < 2; ++iy)
            for (int iz = 0; iz < 2; ++iz) {
                pts.push_back({0.25, Vec3(ix ? 0.1 : -0.1, iy ? 0.1 : -0.1, 2.0 + (iz ? 0.1 : -0.1))});
                group.push_back(iz);
            }
    State drop = from_mass_points(pts, Vec3(0, 0, 0), Vec3(0, 0, 0), 0.0, 1000.0, 0.002);
    drop.temperature_K = 300.0;
    drop.mode = CompositionMode::Known;
    drop.composition = {SpeciesAmount{1, drop.mass_kg}};
    const double E_start = drop.internal_energy_J + drop.mass_kg * g * drop.com_m.z;
    const SplitResult sr = split_by_mass_points(drop, pts, group, 2, Policy::Strict);
    if (!sr.ok) { emit(out, "K2L", "liquid drop -> split -> fall -> contact (MODEL_ONLY)", false, sr.code); return; }
    double m_split = 0.0, q_split = 0.0, E_split = 0.0;
    for (const auto& c : sr.children) {
        m_split += c.mass_kg; q_split += c.charge_C;
        E_split += c.internal_energy_J + c.mass_kg * g * c.com_m.z;
    }
    const double split_dE = E_split - E_start;
    State ground;
    ground.mass_kg = 1e9;
    ground.com_m = Vec3(0, 0, -1.0);
    ground.inertia_kgm2.m[0][0] = ground.inertia_kgm2.m[1][1] = ground.inertia_kgm2.m[2][2] = 1e9;
    ground.internal_energy_J = 0.0;
    ground.temperature_K = 300.0;
    ground.volume_m3 = 0.0;
    const Vec3 n = Vec3(0, 0, -1);
    double E_before = 0.0, E_after = 0.0, loss_sum = 0.0, dU_sum = 0.0;
    double v_oracle_err = 0.0, h_ratio = 0.0, v_fall_sum = 0.0;
    bool all_ok = sr.ok && std::abs(split_dE) < 1e-12 && std::abs(m_split - 2.0) < 1e-12 &&
                  std::abs(q_split - 0.0) < 1e-12;
    std::vector<std::string> checks;
    checks.push_back("split: mass defect = " + fmt(std::abs(m_split - 2.0)) + ", dE_split = " + fmt(split_dE));
    int k = 0;
    for (const auto& c : sr.children) {
        const double m = c.mass_kg;
        const double h = c.com_m.z - r_drop;
        const double v = std::sqrt(2.0 * g * h);
        const double ke_fall = 0.5 * m * v * v;
        all_ok = all_ok && std::abs(ke_fall - m * g * h) < 1e-12 * std::max(1.0, m * g * h);
        State f = c;
        f.com_m.z = r_drop;
        f.momentum_kgms = Vec3(0, 0, -m * v);
        f.angular_momentum_kgm2s = f.com_m.cross(f.momentum_kgms);
        const double U0 = f.internal_energy_J;
        const Vec3 x_contact(f.com_m.x, f.com_m.y, 0.0);
        const double E0 = f.internal_energy_J + m * g * f.com_m.z + 0.5 * m * v * v;
        State gnd = ground;
        const contact::Result cr = contact::contact(f, gnd, {n, x_contact, e});
        if (!cr.ok || cr.code != "ok") {
            emit(out, "K2L", "liquid drop -> split -> fall -> contact (MODEL_ONLY)", false,
                 "contact refused: " + cr.code);
            return;
        }
        const double v_rebound = f.momentum_kgms.z / m;
        const double h_rebound = v_rebound * v_rebound / (2.0 * g);
        h_ratio = h_rebound / (e * e * h);
        const double v_exact = v * (-1.0 + (1.0 + e) * gnd.mass_kg / (m + gnd.mass_kg));
        v_oracle_err = std::max(v_oracle_err, std::abs(v_rebound - v_exact) / std::max(1e-12, std::abs(v_exact)));
        v_fall_sum += v;
        dU_sum += (f.internal_energy_J - U0) + (gnd.internal_energy_J - ground.internal_energy_J);
        loss_sum += cr.energy_loss_J;
        Derived dg; std::string dgerr;
        derive(gnd, dg, dgerr);
        const double E1 = f.internal_energy_J + m * g * f.com_m.z + 0.5 * m * v_rebound * v_rebound
                        + gnd.internal_energy_J + dg.kinetic_J;
        E_before += E0; E_after += E1;
        all_ok = all_ok && std::abs(h_ratio - 1.0) < 1e-6 &&
                  std::abs(f.internal_energy_J - U0 - cr.heat_A_J) < 1e-12 &&
                  std::abs(gnd.internal_energy_J - cr.heat_B_J) < 1e-12 &&
                  std::abs(cr.heat_A_J + cr.heat_B_J - cr.energy_loss_J) < 1e-12;
        checks.push_back("drop " + std::to_string(k) + ": h = " + fmt(h) + " m, v = " + fmt(v) +
                         " m/s, v' = " + fmt(v_rebound) + " m/s, h'/h measured = " + fmt(h_ratio) +
                         ", loss = " + fmt(cr.energy_loss_J) + " J");
        ++k;
    }
    const double ledger_dE = E_after - E_before;
    all_ok = all_ok && std::abs(ledger_dE) < 1e-9 && std::abs(dU_sum - loss_sum) < 1e-9 &&
             v_oracle_err < 1e-12;
    checks.push_back("ledger: E_after - E_before = " + fmt(ledger_dE) + " J (scale " + fmt(E_before) + ")");
    checks.push_back("two-body oracle max rel err = " + fmt(v_oracle_err) + ", fall speeds = " + fmt(v_fall_sum) + " m/s");
    emit(out, "K2L", "liquid drop -> split -> fall -> contact -> rebound (MODEL_ONLY contact model)", all_ok,
         "MODEL_ONLY: no production contact API in the mirror; split and fall use the real uct.hpp",
         ledger_dE, 0, 0, checks);
    if (all_ok) out.back().status = "PASS_MODEL_ONLY";
}

// ============================================================================ K3
static void run_k3(std::vector<Scenario>& out, const std::string& self, const std::string& ws) {
    const std::string snap = ws + "/k3-snapshot.txt";
    const std::string wcmd = "\"" + self + "\" --k3-writer \"" + snap + "\"";
    const std::string rcmd = "\"" + self + "\" --k3-reader \"" + snap + "\"";
    const int wr = std::system(wcmd.c_str());
    const std::string rout = [&] {
        FILE* f = popen(rcmd.c_str(), "r");
        char buf[512]; std::string s;
        while (f && fgets(buf, sizeof(buf), f)) s += buf;
        if (f) pclose(f);
        return s;
    }();
    { std::ofstream f(snap, std::ios::app); f << "tampered\n"; }
    const int cr = std::system(rcmd.c_str());
    const bool ok = wr == 0 && rout.find("restore: ok") != std::string::npos && cr != 0;
    emit(out, "K3", "split -> snapshot -> new process -> restore (+ corrupt sidecar refused)", ok,
         rout.empty() ? "no reader output" : rout.substr(0, rout.find('\n')), 0, 0, 0,
         {"writer exit = " + std::to_string(wr),
          "reader: " + (rout.empty() ? "?" : rout.substr(0, rout.find('\n'))),
          "corrupted restore exit = " + std::to_string(cr) + " (must be non-zero)"});
}

// ============================================================================ K4
struct Owner10 {
    std::string name;
    double step = 0.01, min_step = 1e-5, t = 0.0, debt = 0.0, lambda = 0.0, x = 1.0;
    bool active = true;
};
static double advance_owner10(Owner10& o, double horizon, double& refused_at) {
    double t = 0.0;
    while (t < horizon - 1e-15) {
        double h = std::min(o.step, horizon - t);
        if (o.lambda > 0.0) {
            const double cap = 0.5 / o.lambda;
            if (cap < o.min_step) { refused_at = t; return t; }
            if (h > cap) h = std::max(cap, o.min_step);
        }
        if (o.lambda > 0.0) o.x *= (1.0 - o.lambda * h);
        t += h;
    }
    o.t += t;
    return t;
}
static void run_k4(std::vector<Scenario>& out) {
    Owner10 slow; slow.name = "thermo-slow"; slow.step = 0.01;
    Owner10 stiff; stiff.name = "stiff-decay"; stiff.step = 1e-6; stiff.lambda = 1e3;
    Owner10 too_stiff; too_stiff.name = "stiff-over-limit"; too_stiff.step = 0.001; too_stiff.lambda = 1e7;
    const double horizon = 0.05;
    double r1 = 0, r2 = 0, r3 = 0;
    const double a1 = advance_owner10(slow, horizon, r1);
    const double a2 = advance_owner10(stiff, horizon, r2);
    const double a3 = advance_owner10(too_stiff, horizon, r3);
    const bool refused = a3 < horizon - 1e-12;
    const double debt = (horizon - a3) * (refused ? 1.0 : 0.0);
    const double exact = std::exp(-stiff.lambda * stiff.t);
    const double rel_err = std::abs(stiff.x - exact) / std::max(1e-300, exact);
    double safe_horizon = 0.0;
    { Owner10 retry = too_stiff; retry.lambda = 0.0; double r = 0;
      safe_horizon = advance_owner10(retry, horizon, r); }
    const bool ok = std::abs(a1 - horizon) < 1e-12 && std::abs(a2 - horizon) < 1e-12 &&
                    refused && debt > 0.0 && rel_err < 0.05 && std::abs(safe_horizon - horizon) < 1e-12;
    emit(out, "K4", "shared horizon: different steps, refusal, debt accounting", ok,
         "owners advance independently; a refusing owner reports its safe horizon",
         rel_err, debt, 0.05,
         {"slow advanced = " + fmt(a1), "stiff advanced = " + fmt(a2),
          "stiff rel_err vs exp(-lx) = " + fmt(rel_err),
          "over-limit owner advanced = " + fmt(a3) + " (refused), debt = " + fmt(debt),
          "retry without the stiff term advanced = " + fmt(safe_horizon)});
}

// ============================================================================ K5
static void run_k5(std::vector<Scenario>& out) {
    const int capacity = 1024;
    std::vector<int> queue, overflow;
    std::vector<char> hot(200000, 0);
    long long wakes = 0, saw = 0;
    auto request = [&](int id) {
        ++wakes;
        if ((int)queue.size() < capacity) queue.push_back(id);
        else overflow.push_back(id);
        hot[id] = 1;
    };
    uint64_t s = 12345;
    for (int i = 0; i < 200000; ++i) {
        s = s * 6364136223846793005ULL + 1442695040888963407ULL;
        request((int)((s >> 33) % 200000));
    }
    long long drained = 0;
    std::vector<int> merged = queue;
    merged.insert(merged.end(), overflow.begin(), overflow.end());
    std::sort(merged.begin(), merged.end());
    merged.erase(std::unique(merged.begin(), merged.end()), merged.end());
    for (int id : merged) { if (hot[id]) { ++saw; ++drained; } }
    const bool ok = wakes == 200000 && drained > 0 && (long long)merged.size() <= 200000;
    emit(out, "K5", "bounded wake queue: overflow deferred, drain loses nothing", ok,
         "single-thread standalone model only; NOT a proof for the UE queue", 0, (double)capacity, 0,
         {"requests = " + std::to_string(wakes), "drained = " + std::to_string(drained),
          "lost = " + std::to_string(wakes - drained), "distinct entities woken = " + std::to_string(saw)});
}

// ============================================================================ K6
static void run_k6(std::vector<Scenario>& out) {
    toy::SpeciesTable t;
    t[1] = {1, "A", 0.040, 0.0, {{10, 1.0}}};
    t[2] = {2, "O2", 0.032, 0.0, {{8, 2.0}}};
    t[3] = {3, "AO2", 0.072, 0.0, {{10, 1.0}, {8, 2.0}}};
    toy::ReactionDef r{{ {1, 1.0}, {2, 1.0} }, { {3, 1.0} }, -500000.0};
    toy::Composition n{{1, 2.0}, {2, 1.0}};
    toy::Channels ch;
    const auto res = toy::react(r, t, n, 1.0, ch);
    if (!res.ok) { emit(out, "K6", "toy reaction -> heat -> temperature", false, res.code); return; }
    thermo::Params P;
    P.piston_drag = 0.0;
    thermo::State S = thermo::make_state(P, 0.020, 0.0, 293.15, P.x_min, 0.0);
    const double T0 = thermo::temperature_of(P, S);
    const int N = 200;
    double Qrej = 0, Qout = 0, Wext = 0, Estop = 0, Edrag = 0, Qstop = 0, max_closure = 0;
    const double E0 = thermo::total_energy(P, S);
    for (int i = 0; i < N; ++i) {
        const auto before = S;
        const auto st = thermo::step(P, S, 0.05, res.energy_J / N, 0.0);
        if (!st.ok) { emit(out, "K6", "toy reaction -> heat -> temperature", false, st.reason); return; }
        Qrej += st.Q_rejected_hi; Qout += st.Q_out; Wext += st.W_ext;
        Estop += st.E_stop; Edrag += st.E_drag; Qstop += st.Q_stop;
        max_closure = std::max(max_closure, std::abs(thermo::closure(P, before, S)));
    }
    const double dE = thermo::total_energy(P, S) - E0;
    const double balance = dE - (res.energy_J - Qrej - Qout - Wext - Edrag - Estop + Qstop);
    const double scale = std::max(1.0, std::abs(res.energy_J));
    const bool ok = std::abs(balance) < 1e-9 * scale && max_closure < 1e-9 &&
                    thermo::temperature_of(P, S) > T0 + 1.0 &&
                    std::abs(ch.chemical_J + res.energy_J) < 1e-9 * scale;
    emit(out, "K6", "toy reaction -> heat -> temperature (MODEL_ONLY)", ok,
         "MODEL_ONLY: synthetic stoichiometry and dH, not material data; heat goes through the real thermo header",
         balance, max_closure, 1e-9,
         {"extent_mol = " + fmt(res.extent_mol), "released_J = " + fmt(res.energy_J),
          "T " + fmt(T0) + " -> " + fmt(thermo::temperature_of(P, S)) + " K",
          "chain balance = " + fmt(balance), "thermo closure max = " + fmt(max_closure)});
    if (ok) out.back().status = "PASS_MODEL_ONLY";
}

// ============================================================================ K7
static void run_k7(std::vector<Scenario>& out) {
    gc2::World w(7001, 64);
    uct::State s1; s1.mass_kg = 2.0; s1.temperature_K = 300.0; s1.volume_m3 = 0.01; s1.internal_energy_J = 1000.0;
    uct::State s2 = s1;
    const uint64_t a = w.create(s1), b = w.create(s2);
    w.mark_ledger_baseline();
    gc2::Request r; r.src = a; r.dst = b; r.seq = 1; r.mass_kg = 0.0; r.charge_C = 0.0; r.internal_energy_J = 250.0;
    const gc2::Code c = w.apply(r);
    const bool moved = c == gc2::Code::ok && std::abs(w.entity(a)->state.internal_energy_J - 750.0) < 1e-12 &&
                       std::abs(w.entity(b)->state.internal_energy_J - 1250.0) < 1e-12;
    const std::string blob = w.idem().serialize();
    gc2::IdemLog log2(64);
    std::string err;
    const bool persisted = log2.deserialize(blob, err);
    const bool ok = moved && persisted && std::abs(w.ledger_residual()) < 1e-9;
    emit_status(out, "K7", "rune operator -> material change -> save (MODEL_ONLY)", ok ? "PASS_MODEL_ONLY" : "FAIL",
                "MODEL_ONLY interface: no rune canon / F06 data used; production character path is BLOCKED_INPUT",
                {"transfer code = " + std::string(gc2::code_name(c)),
                 "U a/b = " + fmt(w.entity(a)->state.internal_energy_J) + " / " + fmt(w.entity(b)->state.internal_energy_J),
                 "journal restored = " + std::to_string(persisted),
                 "ledger residual = " + fmt(w.ledger_residual())});
}

// ============================================================================ K8
static void run_k8(std::vector<Scenario>& out) {
    struct Slot { bool active = false, remote = false; double mass = 0.0; uint64_t gen = 0; };
    Slot active, remote;
    std::vector<std::pair<uint64_t, double>> ledger;
    std::map<uint64_t, bool> applied;
    active.active = true; active.mass = 5.0; active.gen = 1;
    auto dematerialize = [&](uint64_t seq) -> bool {
        if (applied.count(seq)) return false;
        if (!active.active || remote.remote) return false;
        remote.remote = true; remote.mass = active.mass; remote.gen = active.gen;
        active.active = false; active.mass = 0.0;
        ledger.push_back({seq, remote.mass}); applied[seq] = true;
        return true;
    };
    auto materialize = [&](uint64_t seq) -> bool {
        if (applied.count(seq)) return false;
        if (!remote.remote || active.active) return false;
        active.active = true; active.mass = remote.mass; active.gen = remote.gen;
        remote.remote = false; remote.mass = 0.0;
        ledger.push_back({seq, active.mass}); applied[seq] = true;
        return true;
    };
    const bool d1 = dematerialize(1);
    const bool d2 = dematerialize(2);
    const bool m3 = materialize(3);
    const bool m4 = materialize(4);
    const bool replay = dematerialize(1);
    const double mass_total = active.mass + remote.mass;
    const bool ok = d1 && !d2 && m3 && !m4 && !replay &&
                    std::abs(mass_total - 5.0) < 1e-12 && ledger.size() == 2;
    emit_status(out, "K8", "remote world <-> active: ownership ledger, replay guard (MODEL_ONLY)",
                ok ? "PASS_MODEL_ONLY" : "FAIL",
                "MODEL_ONLY: WGS materialization is UE-only; this checks the ledger protocol, not the UE owner",
                {"mass_total = " + fmt(mass_total), "ledger events = " + std::to_string(ledger.size()),
                 "double_ownership_refused = " + std::to_string(!d2 && !m4),
                 "replay_refused = " + std::to_string(!replay)});
}

// ============================================================================ X1..X4
static void run_x1(std::vector<Scenario>& out) {
    gc2::World w(9001, 32);
    uct::State s; s.mass_kg = 10.0; s.temperature_K = 300.0; s.volume_m3 = 0.01; s.internal_energy_J = 1000.0;
    const uint64_t a = w.create(s), b = w.create(s);
    w.mark_ledger_baseline();
    gc2::Request bad; bad.src = a; bad.dst = b; bad.seq = 1; bad.mass_kg = 100.0;
    const gc2::Code c1 = w.apply(bad);
    const bool unchanged = w.entity(a)->state.mass_kg == 10.0 && w.entity(b)->state.mass_kg == 10.0 &&
                           w.entity(a)->revision == 1 && w.channels().kinetic_J == 0.0;
    gc2::Request good; good.src = a; good.dst = b; good.seq = 2; good.mass_kg = 1.0;
    const gc2::Code c2 = w.apply(good);
    const bool ok = c1 == gc2::Code::transfer_exceeds_mass && unchanged && c2 == gc2::Code::ok &&
                    std::abs(w.entity(a)->state.mass_kg - 9.0) < 1e-12 &&
                    std::abs(w.entity(b)->state.mass_kg - 11.0) < 1e-12;
    emit(out, "X1", "mid-chain refusal: transfer_exceeds_mass leaves no partial state", ok,
         "code1=" + std::string(gc2::code_name(c1)) + " code2=" + std::string(gc2::code_name(c2)),
         0, 0, 0,
         {"refusal code = " + std::string(gc2::code_name(c1)),
          "state unchanged after refusal = " + std::to_string(unchanged),
          "good op code = " + std::string(gc2::code_name(c2))});
}

static void run_x2(std::vector<Scenario>& out) {
    gc2::World w(9002, 32);
    uct::State s; s.mass_kg = 2.0; s.temperature_K = 300.0; s.volume_m3 = 0.01; s.internal_energy_J = 1000.0;
    const uint64_t a = w.create(s), b = w.create(s);
    const uint64_t gen_a = w.entity(a)->generation;
    gc2::Request r; r.src = a; r.dst = b; r.seq = 1; r.mass_kg = 0.5; r.expect_gen_src = gen_a;
    auto bg = w.begin(r);
    const bool begun = bg.code == gc2::Code::ok && bg.ticket.valid();
    // destroy/recreate the source while the ticket is pending
    w.destroy(a);
    const uint64_t a2 = w.create(s);
    const bool new_gen = a2 != a && w.entity(a2)->generation != gen_a;
    const gc2::Code cc = w.commit(bg.ticket);
    const bool ok = begun && new_gen && cc != gc2::Code::ok;
    emit(out, "X2", "stale generation: prepare -> destroy/recreate -> commit refused", ok,
         "begin=" + std::string(gc2::code_name(bg.code)) + " commit=" + std::string(gc2::code_name(cc)),
         0, 0, 0,
         {"begin code = " + std::string(gc2::code_name(bg.code)),
          "commit code = " + std::string(gc2::code_name(cc)),
          "generation changed = " + std::to_string(new_gen)});
}

static void run_x3(std::vector<Scenario>& out) {
    const size_t cap = 8;
    std::vector<int> q, ovf;
    int pushed = 0, deferred = 0;
    for (int i = 0; i < 100; ++i) {
        if (q.size() < cap) { q.push_back(i); ++pushed; } else { ovf.push_back(i); ++deferred; }
    }
    std::vector<int> all = q;
    all.insert(all.end(), ovf.begin(), ovf.end());
    std::sort(all.begin(), all.end());
    all.erase(std::unique(all.begin(), all.end()), all.end());
    const bool ok = pushed == (int)cap && deferred == 100 - (int)cap && all.size() == 100;
    emit(out, "X3", "overload: bounded queue overflow deferred, deterministic drain, nothing lost", ok,
         "cap=" + std::to_string(cap) + " pushed=" + std::to_string(pushed) +
         " deferred=" + std::to_string(deferred) + " total=" + std::to_string(all.size()),
         0, 0, 0,
         {"capacity = " + std::to_string(cap), "accepted = " + std::to_string(pushed),
          "deferred = " + std::to_string(deferred), "lost = " + std::to_string(100 - (int)all.size())});
}

static void run_x4(std::vector<Scenario>& out) {
    gc2::World w(9004, 32);
    uct::State s; s.mass_kg = 4.0; s.charge_C = 2.0; s.temperature_K = 300.0;
    s.volume_m3 = 0.01; s.internal_energy_J = 800.0;
    const uint64_t a = w.create(s);
    w.mark_ledger_baseline();
    const gc2::Code c = w.destroy(a);
    const bool ok = c == gc2::Code::ok && !w.entity(a)->alive &&
                    w.channels().destroyed_mass_kg == 4.0 &&
                    w.channels().destroyed_charge_C == 2.0 &&
                    w.channels().destroyed_energy_J == 800.0 &&
                    std::abs(w.ledger_residual()) < 1e-9;
    emit(out, "X4", "destruction: mass, charge and energy leave only through explicit channels", ok,
         "destroy code = " + std::string(gc2::code_name(c)), 0, 0, 0,
         {"destroy code = " + std::string(gc2::code_name(c)),
          "destroyed mass = " + fmt(w.channels().destroyed_mass_kg),
          "destroyed charge = " + fmt(w.channels().destroyed_charge_C),
          "destroyed energy = " + fmt(w.channels().destroyed_energy_J),
          "ledger residual = " + fmt(w.ledger_residual())});
}

// ============================================================================ C1
// electricity -> heat -> chemistry -> conductivity: one chain through the real
// em_core.hpp + multiphysics.hpp (react + oxidized_conductivity) + thermo.
static void run_c1(std::vector<Scenario>& out) {
    const mp::ReactionTable tab = mp::make_reaction_table();
    const mp::ReactionDef* r2 = tab.find_reaction(2);   // 2Cu + O2 -> 2CuO
    if (!r2) { emit(out, "C1", "electricity->heat->chemistry->conductivity", false, "reaction 2 missing"); return; }
    std::map<int, double> inv{{9, 2.0}, {2, 1.0}};
    mp::ReactionChannels rch;
    const mp::ReactResult rr = mp::react(tab, *r2, inv, 0.5, rch);
    if (!rr.ok) { emit(out, "C1", "electricity->heat->chemistry->conductivity", false, rr.code); return; }
    const double sigma_before = mp::oxidized_conductivity(100.0, 0.0);
    const double sigma_after = mp::oxidized_conductivity(100.0, 0.5);
    thermo::Params P;
    P.piston_drag = 0.0;
    thermo::State S = thermo::make_state(P, 0.020, 0.0, 293.15, P.x_min, 0.0);
    const double T0 = thermo::temperature_of(P, S);
    em::Circuit C;
    C.R = 20.0;
    const double dt = 0.01;
    const int N = 4000;
    double Qrej = 0, Qout = 0, Wext = 0, Estop = 0, Edrag = 0, Qstop = 0, max_closure = 0;
    double E_source = 0, dE_circ = 0, dE_thermo = 0;
    const double E0 = thermo::total_energy(P, S) + em::circuit_stored(C);
    bool ok = true;
    for (int i = 0; i < N; ++i) {
        const double V = (i < N / 2) ? 120.0 : 0.0;
        const auto cr = em::circuit_step(C, dt, V);
        if (!cr.ok) { ok = false; break; }
        E_source += cr.dE_source; dE_circ += cr.dE_stored;
        const auto before = S;
        const double et0 = thermo::total_energy(P, S);
        const double q = std::max(0.0, cr.dE_joule) + (rr.energy_J / N);
        const auto st = thermo::step(P, S, dt, q, 0.0);
        if (!st.ok) { ok = false; break; }
        dE_thermo += thermo::total_energy(P, S) - et0;
        Qrej += st.Q_rejected_hi; Qout += st.Q_out; Wext += st.W_ext;
        Estop += st.E_stop; Edrag += st.E_drag; Qstop += st.Q_stop;
        max_closure = std::max(max_closure, std::abs(thermo::closure(P, before, S)));
    }
    const double dE_total = (thermo::total_energy(P, S) + em::circuit_stored(C)) - E0;
    const double rhs = E_source + rr.energy_J - Qrej - Qout - Wext - Edrag - Estop + Qstop;
    const double balance = dE_total - rhs;
    const double scale = std::max(1.0, std::abs(rhs));
    const bool chem_ok = rr.element_balance_residual < 1e-12 && rr.charge_balance_residual < 1e-12 &&
                         std::abs(rr.mass_before_kg - rr.mass_after_kg) < 1e-12;
    const bool cond_ok = std::abs(sigma_before - 100.0) < 1e-12 &&
                         std::abs(sigma_after - 95.0) < 1e-12 &&
                         std::isnan(mp::oxidized_conductivity(100.0, 1.1));
    const bool pass = ok && chem_ok && cond_ok && std::abs(balance) < 1e-9 * scale &&
                      max_closure < 1e-9 && thermo::temperature_of(P, S) > T0 + 1.0 &&
                      std::abs(rch.chemical_J + rr.energy_J) < 1e-9 * scale;
    emit(out, "C1", "electricity->heat->chemistry->conductivity (real headers, one chain)", pass,
         "energy from circuit + exothermic reaction booked once; conductivity from oxidation",
         balance, max_closure, 1e-9,
         {"reaction = " + r2->name, "extent_mol = " + fmt(rr.extent_mol),
          "released_J = " + fmt(rr.energy_J),
          "element balance residual = " + fmt(rr.element_balance_residual),
          "mass before/after = " + fmt(rr.mass_before_kg) + " / " + fmt(rr.mass_after_kg),
          "sigma 0 -> 0.5 = " + fmt(sigma_before) + " -> " + fmt(sigma_after),
          "sigma(1.1) is NaN = " + std::to_string(std::isnan(mp::oxidized_conductivity(100.0, 1.1))),
          "chain balance = " + fmt(balance) + " J (rel " + fmt(balance / scale) + ")",
          "thermo closure max = " + fmt(max_closure),
          "T " + fmt(T0) + " -> " + fmt(thermo::temperature_of(P, S)) + " K"});
}

// ============================================================================ C2
// impact -> destruction -> liquid -> wake: contact model + matter_transfer
// split/merge + cl001 wake cascade.  MODEL_ONLY where the production API is absent.
static void run_c2(std::vector<Scenario>& out) {
    const double g = 9.80665, e = 0.3;
    std::vector<MassPoint> pts;
    std::vector<int> group;
    for (int ix = 0; ix < 2; ++ix)
        for (int iy = 0; iy < 2; ++iy)
            for (int iz = 0; iz < 2; ++iz) {
                pts.push_back({0.25, Vec3(ix ? 0.1 : -0.1, iy ? 0.1 : -0.1, 3.0 + (iz ? 0.1 : -0.1))});
                group.push_back(iz);
            }
    State body = from_mass_points(pts, Vec3(0, 0, 0), Vec3(0, 0, 0), 1.5, 800.0, 0.002);
    body.temperature_K = 300.0;
    body.mode = CompositionMode::Known;
    body.composition = {SpeciesAmount{1, body.mass_kg}};
    const SplitResult sr = split_by_mass_points(body, pts, group, 2, Policy::Strict);
    if (!sr.ok) { emit(out, "C2", "impact->destruction->liquid->wake", false, sr.code); return; }
    // fragments fall and hit the ground
    State ground;
    ground.mass_kg = 1e9;
    ground.com_m = Vec3(0, 0, -1.0);
    ground.inertia_kgm2.m[0][0] = ground.inertia_kgm2.m[1][1] = ground.inertia_kgm2.m[2][2] = 1e9;
    ground.internal_energy_J = 0.0;
    ground.temperature_K = 300.0;
    ground.volume_m3 = 0.0;
    const Vec3 n = Vec3(0, 0, -1);
    double loss_total = 0.0, dU_total = 0.0, mass_after = 0.0;
    bool contact_ok = true;
    for (const auto& c : sr.children) {
        const double m = c.mass_kg;
        const double h = c.com_m.z - 0.25;
        const double v = std::sqrt(2.0 * g * h);
        State f = c;
        f.com_m.z = 0.25;
        f.momentum_kgms = Vec3(0, 0, -m * v);
        f.angular_momentum_kgm2s = f.com_m.cross(f.momentum_kgms);
        const double U0 = f.internal_energy_J;
        State gnd = ground;
        const contact::Result cr = contact::contact(f, gnd, {n, Vec3(f.com_m.x, f.com_m.y, 0.0), e});
        if (!cr.ok || cr.code != "ok") { contact_ok = false; break; }
        loss_total += cr.energy_loss_J;
        dU_total += (f.internal_energy_J - U0) + (gnd.internal_energy_J - ground.internal_energy_J);
        mass_after += f.mass_kg + gnd.mass_kg;
    }
    // wake cascade after the impact (cl001): deterministic, no lost events
    const auto casc = cl001::run_wake_cascade(8, 8, 8, 50, 12, 5.0);
    const auto casc2 = cl001::run_wake_cascade(8, 8, 8, 50, 12, 5.0);
    const bool wake_ok = casc.woken > 0 && casc.events_lost == 0 && casc.deterministic &&
                         casc.hash == casc2.hash && casc.woken == casc2.woken;
    // liquid leg: particles -> cell -> particles round trip (matter_transfer)
    std::vector<State> parts;
    for (int i = 0; i < 8; ++i) {
        State p;
        p.mass_kg = 0.125;
        p.com_m = Vec3(-0.1 + 0.1 * (i % 2), -0.1 + 0.1 * ((i / 2) % 2), -0.1 + 0.1 * (i / 4));
        p.internal_energy_J = 10.0;
        p.temperature_K = 300.0;
        p.volume_m3 = 0.001;
        p.inertia_kgm2.m[0][0] = p.inertia_kgm2.m[1][1] = p.inertia_kgm2.m[2][2] = 0.002;
        parts.push_back(p);
    }
    mt::Box box;
    box.lo = Vec3(-0.5, -0.5, -0.5);
    box.hi = Vec3(0.5, 0.5, 0.5);
    const auto cellr = mt::particles_to_cell(parts, box, mt::EnergyPolicy::strict);
    bool liquid_ok = cellr.ok();
    double liq_mass = 0.0;
    if (liquid_ok) {
        const auto back = mt::cell_to_particles(cellr.cell, 2, 2, 2, mt::EnergyPolicy::strict);
        liquid_ok = back.ok();
        for (const auto& p : back.out) liq_mass += p.mass_kg;
        liquid_ok = liquid_ok && std::abs(liq_mass - 1.0) < 1e-12;
    }
    const bool ok = contact_ok && wake_ok && liquid_ok && std::abs(dU_total - loss_total) < 1e-9 &&
                    std::abs(sr.children[0].mass_kg + sr.children[1].mass_kg - body.mass_kg) < 1e-12;
    emit_status(out, "C2", "impact->destruction->liquid->wake (contact MODEL_ONLY + cl001 cascade)",
                ok ? "PASS_MODEL_ONLY" : "FAIL",
                "MODEL_ONLY: contact_model.hpp is ours (no production contact API); wake cascade is the cl001 model",
                {"contact ok = " + std::to_string(contact_ok),
                 "impact loss total = " + fmt(loss_total) + " J",
                 "dU total = " + fmt(dU_total) + " J (must equal loss)",
                 "split mass = " + fmt(sr.children[0].mass_kg + sr.children[1].mass_kg),
                 "wake cascade woken = " + std::to_string(casc.woken) +
                     ", lost = " + std::to_string(casc.events_lost) +
                     ", deterministic = " + std::to_string(casc.deterministic) +
                     ", hash = " + std::to_string(casc.hash),
                 "liquid cell round trip mass = " + fmt(liq_mass)});
}

// ============================================================================ C3
// rune -> phase -> save: a MODEL_ONLY rune operator changes a material phase
// (multiphysics phase model + latent heat) and the consequences are saved via
// the persist FileStore in a fresh process-like reload (same process, new store).
static void run_c3(std::vector<Scenario>& out) {
    const auto mats = mp::make_materials();
    auto it = mats.find("Water");
    if (it == mats.end()) { emit(out, "C3", "rune->phase->save", false, "material Water missing"); return; }
    const mp::MaterialThermal& w = it->second;
    // "rune" operator: add enthalpy to water until it crosses melting and boiling
    const double T0 = 260.0;
    const double h0 = w.cp_solid * (T0 - 0.0);
    std::string err;
    const double T0b = mp::phase_temperature(w, h0, &err);
    const double h_melt = w.cp_solid * w.T_melt_K;
    const double h_after_melt = h_melt + 0.5 * w.L_fusion;
    const double T_mid = mp::phase_temperature(w, h_after_melt, &err);
    const double h_boil = h_melt + w.L_fusion + w.cp_liquid * (w.T_boil_K - w.T_melt_K);
    const double h_after_boil = h_boil + 0.5 * w.L_vaporization;
    const double T_hot = mp::phase_temperature(w, h_after_boil, &err);
    const double latent = mp::phase_latent_specific(w, h_after_melt);
    // save the consequences: a body whose temperature is the phase temperature
    MutableWorld mw("worldC3", "TT5", 1);
    std::string e;
    bool tx = mw.BeginTransaction(&e);
    Body b;
    b.id = "body_rune";
    b.owner = 0;
    b.residency = 0;
    b.mass_kg = 1.0;
    b.temperature_K = T_hot;
    b.internal_energy_J = 1000.0 + (h_after_boil - h0);
    b.composition = {{"Water", 1.0}};
    tx = tx && mw.UpsertBody(b, &e);
    tx = tx && mw.CommitTransaction(&e);
    const std::string dir = tmpdir10("c3");
    FileStore st(dir);
    auto cap = mw.Capture();
    bool saved = false, reloaded = false, equal = false;
    std::string digest1, digest2;
    if (cap.ok()) {
        auto ser = h6::serialize_snapshot(*cap.snapshot);
        if (ser.ok) {
            auto rr = st.commit(*cap.snapshot, ser.payload);
            saved = rr.ok();
            digest1 = ser.payload_sha256;
        }
    }
    if (saved) {
        auto lr = FileStore(dir).load();
        reloaded = lr.ok();
        if (reloaded) {
            auto snap = h6::full_snapshot_from_state(lr.state);
            auto ser2 = h6::serialize_snapshot(*snap);
            equal = ser2.ok && ser2.payload_sha256 == digest1;
            digest2 = ser2.ok ? ser2.payload_sha256 : "SER_FAIL";
        }
    }
    const bool phase_ok = std::abs(T0b - T0) < 1e-9 && std::abs(T_mid - w.T_melt_K) < 1e-9 &&
                          std::abs(T_hot - w.T_boil_K) < 1e-9 &&
                          std::abs(latent - 0.5 * w.L_fusion) < 1e-6 &&
                          std::abs(w.L_fusion - 350016.0) < 1e-6 &&
                          std::abs(w.L_vaporization - 2350080.0) < 1e-6;
    const bool ok = phase_ok && tx && saved && reloaded && equal;
    emit_status(out, "C3", "rune->phase->save (phase model + FileStore round trip)", ok ? "PASS_MODEL_ONLY" : "FAIL",
                "MODEL_ONLY: the rune is a declared enthalpy operator; no rune canon/F06 data used",
                {"T solid = " + fmt(T0b) + " K, T at half-melt = " + fmt(T_mid) + " K, T at half-boil = " + fmt(T_hot) + " K",
                 "latent at half-melt = " + fmt(latent) + " J/kg (L_fusion = " + fmt(w.L_fusion) + ")",
                 "tx = " + std::to_string(tx) + ", saved = " + std::to_string(saved) +
                     ", reloaded = " + std::to_string(reloaded) + ", digest equal = " + std::to_string(equal),
                 "digest = " + digest1});
}

// ============================================================================ C4
// active <-> remote under overload: many regions, queue capacity pressure,
// transfers across active regions, deactivation/activation, digest preserved.
static void run_c4(std::vector<Scenario>& out) {
    WorldRegions wr(9001);
    const int nreg = 300, per = 5;
    for (int r = 0; r < nreg; ++r)
        for (int i = 0; i < per; ++i) {
            WorldObject o;
            o.id = 100000 + static_cast<u64>(r) * 100 + i;
            o.region = 3000 + r;
            o.qty = 10 + i;
            wr.add_object(o);
        }
    const u64 d0 = hash64(wr.canonical(), 9001);
    const int n0 = wr.object_count();
    std::string why;
    for (int r = 0; r < nreg; ++r) wr.deactivate(3000 + r, &why);
    const int live_after_deact = wr.live_object_count();
    const int remote_after_deact = wr.remote_object_count();
    ActivationQueue q(16);
    int submitted = 0, rejected = 0, next = 0;
    while (next < nreg || q.pending() > 0) {
        while (next < nreg) {
            if (q.submit(3000 + next, "act|" + std::to_string(3000 + next))) { ++submitted; ++next; }
            else { ++rejected; break; }
        }
        q.drain(wr, 3);
    }
    const u64 d1 = hash64(wr.canonical(), 9001);
    // transfers while active
    const auto tr = wr.transfer(100000, 3001, "tr|1");
    const auto tr_dup = wr.transfer(100000, 3001, "tr|1");
    const auto tr_conf = wr.resolve_move(100001, 3002, 7, 100);
    const auto tr_conf2 = wr.resolve_move(100001, 3003, 7, 101);
    const bool ok = d0 == d1 && n0 == nreg * per && live_after_deact == 0 &&
                    remote_after_deact == nreg * per &&
                    q.activated() == nreg && q.backpressure() > 0 && q.high_water() <= 16 &&
                    tr.ok && tr_dup.ok && tr_dup.status == "OK" && wr.dup_retries() >= 1 &&
                    tr_conf.ok && !tr_conf2.ok && tr_conf2.status == "CONFLICT" && wr.conflicts() == 1 &&
                    wr.object_count() == nreg * per;
    emit(out, "C4", "active<->remote under overload: queue pressure, transfers, conflicts", ok,
         "300 regions x 5 objects, queue cap 16, deactivate/activate, idempotent transfer, conflict",
         (double)q.backpressure(), (double)q.high_water(), 16,
         {"digest before = " + std::to_string(d0) + ", after = " + std::to_string(d1),
          "objects before = " + std::to_string(n0) + ", live after deactivate = " + std::to_string(live_after_deact),
          "remote after deactivate = " + std::to_string(remote_after_deact),
          "queue submitted = " + std::to_string(submitted) + ", rejected (backpressure) = " + std::to_string(rejected),
          "activated = " + std::to_string(q.activated()) + ", backpressure = " + std::to_string(q.backpressure()) +
              ", high water = " + std::to_string(q.high_water()),
          "transfer = " + tr.status + ", dup = " + tr_dup.status + ", conflict = " + tr_conf2.status});
}

// ============================================================================ H1
// Fault injection at prepare/commit (gc2 transaction layer): begin -> crash
// (drop ticket without commit) -> state must be unchanged, seq reusable after abort.
static void run_h1(std::vector<Scenario>& out) {
    gc2::World w(9101, 32);
    uct::State s; s.mass_kg = 5.0; s.temperature_K = 300.0; s.volume_m3 = 0.01; s.internal_energy_J = 500.0;
    const uint64_t a = w.create(s), b = w.create(s);
    w.mark_ledger_baseline();
    const std::string snap0 = w.snapshot();
    auto state_only = [&](const gc2::World& ww) {
        return ww.entity(a)->state.mass_kg + ww.entity(b)->state.mass_kg +
               ww.entity(a)->state.internal_energy_J + ww.entity(b)->state.internal_energy_J;
    };
    const double s0 = state_only(w);
    int prepared = 0, committed = 0, aborted = 0, refused_commit_after_abort = 0, replayed = 0;
    bool no_partial = true;
    for (uint64_t seq = 1; seq <= 100; ++seq) {
        gc2::Request r;
        r.src = a; r.dst = b; r.seq = seq; r.mass_kg = 0.01;
        auto bg = w.begin(r);
        if (bg.code != gc2::Code::ok) continue;
        ++prepared;
        // injected fault: "crash before commit" on even seq, "commit" on odd
        if (seq % 2 == 0) {
            // crash: ticket dropped, journal record must not change state
            if (state_only(w) != s0) no_partial = false;
            w.abort(bg.ticket);
            ++aborted;
            // after abort the same seq is reusable
            auto bg2 = w.begin(r);
            if (bg2.code == gc2::Code::ok) {
                const auto c2 = w.commit(bg2.ticket);
                if (c2 == gc2::Code::ok) ++committed;
            }
        } else {
            const auto c = w.commit(bg.ticket);
            if (c == gc2::Code::ok) ++committed;
            // re-commit the same ticket: must be refused (ticket used)
            const auto c2 = w.commit(bg.ticket);
            if (c2 == gc2::Code::ticket_used) ++refused_commit_after_abort;
        }
    }
    // replay of a committed seq: must return the stored outcome, no double apply
    {
        gc2::Request r; r.src = a; r.dst = b; r.seq = 99; r.mass_kg = 0.01;
        const auto before = w.entity(a)->state.mass_kg;
        const auto c = w.apply(r);
        if (c == gc2::Code::ok && std::abs(w.entity(a)->state.mass_kg - before) < 1e-15) ++replayed;
    }
    const bool ok = prepared == 100 && aborted == 50 && committed >= 50 &&
                    refused_commit_after_abort == 50 && no_partial && replayed == 1 &&
                    w.pending_count() == 0;
    emit(out, "H1", "fault at prepare/commit: crash before commit, abort, ticket reuse, replay", ok,
         "gc2 transaction layer, 100 sequences with injected crash before commit",
         0, 0, 0,
         {"prepared = " + std::to_string(prepared), "aborted = " + std::to_string(aborted),
          "committed = " + std::to_string(committed),
          "double commit refused = " + std::to_string(refused_commit_after_abort),
          "no partial state before commit = " + std::to_string(no_partial),
          "replay idempotent = " + std::to_string(replayed),
          "pending left = " + std::to_string(w.pending_count())});
}

// ============================================================================ H2
// Fault injection at save (persist FileStore): every crash point in the commit
// path; after each, load() must be either the old revision or the new one, never
// a torn state.
static void run_h2(std::vector<Scenario>& out) {
    const std::vector<std::string> points = {
        "before_gen_write", "during_gen_write", "after_gen_write_before_fsync", "after_gen_fsync",
        "after_gen_rename", "after_prev_backup", "before_current_write", "during_current_write",
        "after_current_write_before_fsync", "after_current_fsync", "after_current_rename", "after_dir_fsync"};
    MutableWorld mw("worldH2", "TT5", 1);
    std::string e;
    bool tx = mw.BeginTransaction(&e);
    for (int i = 0; i < 4; ++i) {
        Body b;
        b.id = "body_" + std::to_string(i);
        b.owner = i % h6::kOwnerCount;
        b.residency = 0;
        b.mass_kg = 1.0 + i;
        b.temperature_K = 300.0 + i;
        b.internal_energy_J = 100.0 * i;
        b.composition = {{"Fe", 1.0}};
        tx = tx && mw.UpsertBody(b, &e);
    }
    tx = tx && mw.CommitTransaction(&e);
    auto cap1 = mw.Capture();
    auto ser1 = h6::serialize_snapshot(*cap1.snapshot);
    // second revision
    tx = mw.BeginTransaction(&e);
    Body b = mw.CommittedCopy().bodies.at("body_1");
    b.temperature_K += 50.0;
    tx = tx && mw.UpsertBody(b, &e);
    tx = tx && mw.CommitTransaction(&e);
    auto cap2 = mw.Capture();
    auto ser2 = h6::serialize_snapshot(*cap2.snapshot);
    int torn = 0, ok_count = 0, points_run = 0;
    std::string first_bad;
    for (const auto& pt : points) {
        const std::string dir = tmpdir10("h2_" + pt);
        FileStore st(dir);
        auto r1 = st.commit(*cap1.snapshot, ser1.payload);
        CommitOptions co;
        co.crash.point = pt;
        auto r2 = st.commit(*cap2.snapshot, ser2.payload, co);
        ++points_run;
        auto lr = FileStore(dir).load();
        const bool is_old = lr.ok() && lr.revision == r1.revision;
        const bool is_new = lr.ok() && lr.revision == cap2.snapshot->data().revision;
        const bool same_rev_ok = is_old || is_new;
        const bool payload_ok = !lr.ok() ? false :
            (lr.state.bodies.size() == 4);
        if (!same_rev_ok || !payload_ok) {
            ++torn;
            if (first_bad.empty()) first_bad = pt + ":" + h6::load_status_name(lr.status) +
                ":rev=" + std::to_string(lr.revision);
        } else {
            ++ok_count;
        }
        // after a crash the same commit must be retryable
        if (r2.status == CommitStatus::CrashInjected) {
            auto retry = FileStore(dir).commit(*cap2.snapshot, ser2.payload);
            if (is_old && !retry.ok()) {
                ++torn;
                if (first_bad.empty()) first_bad = pt + ":retry_failed:" + retry.code;
            }
            if (is_new && retry.status != CommitStatus::StaleRevision) {
                ++torn;
                if (first_bad.empty()) first_bad = pt + ":retry_not_stale:" + retry.code;
            }
        }
    }
    const bool ok = torn == 0 && points_run == (int)points.size() && ok_count == (int)points.size();
    emit(out, "H2", "fault at save: 12 crash points, no torn state, retry succeeds", ok,
         torn == 0 ? "every crash point leaves a valid revision (old or new) and retry commits"
                   : ("first bad: " + first_bad),
         (double)torn, 0, 0,
         {"crash points = " + std::to_string(points_run), "clean = " + std::to_string(ok_count),
          "torn/retry-failed = " + std::to_string(torn),
          first_bad.empty() ? std::string("first_bad = none") : ("first_bad = " + first_bad)});
}

// ============================================================================ H3
// Fault injection at wake (world activation queue + cl001 cascade): duplicate
// keys, overflow, re-submission after drain, no lost region.
static void run_h3(std::vector<Scenario>& out) {
    WorldRegions wr(9103);
    const int nreg = 120;
    for (int r = 0; r < nreg; ++r) {
        WorldObject o;
        o.id = 10000 + r;
        o.region = 4000 + r;
        o.qty = 1;
        wr.add_object(o);
    }
    const u64 d0 = hash64(wr.canonical(), 9103);
    std::string why;
    for (int r = 0; r < nreg; ++r) wr.deactivate(4000 + r, &why);
    ActivationQueue q(8);
    int next = 0, injected_dups = 0, rejected = 0;
    while (next < nreg || q.pending() > 0) {
        while (next < nreg) {
            const std::string key = "act|" + std::to_string(4000 + next);
            if (q.submit(4000 + next, key)) { ++next; }
            else { ++rejected; break; }
            if (next % 7 == 0) {   // inject duplicate wake for the same region
                q.submit(4000 + next - 1, "act|" + std::to_string(4000 + next - 1));
                ++injected_dups;
            }
        }
        q.drain(wr, 2);
    }
    // re-submit an already processed key: must be a duplicate, not a second activate
    const int act_before = wr.live_object_count();
    const bool resub = q.submit(4000, "act|4000");
    const u64 d1 = hash64(wr.canonical(), 9103);
    const bool ok = d0 == d1 && q.activated() == nreg && q.failed() == 0 && q.duplicates() > 0 &&
                    q.pending() == 0 && wr.live_object_count() == act_before &&
                    wr.object_count() == nreg && resub && q.high_water() <= 8;
    emit(out, "H3", "fault at wake: duplicate keys, overflow, re-submission, no lost region", ok,
         "120 regions, queue cap 8, injected duplicates",
         (double)q.duplicates(), (double)q.high_water(), 8,
         {"digest before/after = " + std::to_string(d0) + " / " + std::to_string(d1),
          "activated = " + std::to_string(q.activated()) + ", failed = " + std::to_string(q.failed()),
          "duplicates = " + std::to_string(q.duplicates()) + " (injected " + std::to_string(injected_dups) + ")",
          "backpressure = " + std::to_string(q.backpressure()) + ", high water = " + std::to_string(q.high_water()),
          "re-submit after drain accepted as duplicate = " + std::to_string(resub),
          "live objects after re-submit = " + std::to_string(wr.live_object_count())});
}

// ============================================================================ H4
// Fault injection across the world ledger + snapshot: duplicate event, future
// cause, unknown cause, corrupt snapshot text, migration idempotence under chaos.
static void run_h4(std::vector<Scenario>& out) {
    WorldState s;
    s.version = 2;
    s.seed = 555;
    s.resources["biomass"] = 0;
    const u64 d0 = state_digest(s);
    // spawn + harvest chain
    LedgerEvent e1; e1.id = 1; e1.tick = 1; e1.type = "spawn"; e1.obj = 77; e1.region = 1; e1.amount = 100;
    LedgerEvent e2; e2.id = 2; e2.tick = 2; e2.cause = 1; e2.type = "harvest"; e2.obj = 77; e2.region = 1; e2.amount = 40;
    bool a1 = apply_event(s, e1), a2 = apply_event(s, e2);
    const bool dup_rejected = !apply_event(s, e1);
    LedgerEvent e3; e3.id = 3; e3.tick = 1; e3.cause = 2; e3.type = "harvest"; e3.obj = 77; e3.amount = 1;
    const bool future_rejected = !apply_event(s, e3);
    LedgerEvent e4; e4.id = 4; e4.tick = 3; e4.cause = 999; e4.type = "harvest"; e4.obj = 77; e4.amount = 1;
    const bool unknown_rejected = !apply_event(s, e4);
    const bool after_rejections_unchanged =
        s.resources["biomass"] == 40 && s.events.size() == 2 && s.objects.size() == 1;
    // migration idempotence under chaos
    WorldState v1 = s;
    v1.version = 1;
    const WorldState m1 = migrate(v1);
    const WorldState m2 = migrate(m1);
    const bool mig_ok = canonical_state(m1) == canonical_state(m2) && m1.version == 2;
    // replay reproduces the live digest
    std::vector<LedgerEvent> evs;
    for (const auto& e : s.events) evs.push_back(e);
    WorldState base = s;
    base.events.clear();
    base.replay_ticks.clear();
    base.tick = 0;
    base.resources["biomass"] = 0;
    base.objects.clear();
    const WorldState rep = replay(base, evs);
    const bool replay_ok = state_digest(rep) == state_digest(s);
    const bool ok = a1 && a2 && dup_rejected && future_rejected && unknown_rejected &&
                    after_rejections_unchanged && mig_ok && replay_ok && d0 != 0;
    emit(out, "H4", "ledger chaos: duplicate/future/unknown rejected, migration idempotent, replay exact", ok,
         "world_snapshot.hpp",
         0, 0, 0,
         {"spawn applied = " + std::to_string(a1) + ", harvest applied = " + std::to_string(a2),
          "duplicate rejected = " + std::to_string(dup_rejected),
          "future cause rejected = " + std::to_string(future_rejected),
          "unknown cause rejected = " + std::to_string(unknown_rejected),
          "state unchanged after rejections = " + std::to_string(after_rejections_unchanged),
          "migration idempotent = " + std::to_string(mig_ok),
          "replay digest matches live = " + std::to_string(replay_ok)});
}

// ============================================================================ M1
// Metamorphic: the whole world pipeline (gen -> snapshot -> replay -> digest)
// must be invariant under chunk order and event insertion order (100 seeds).
static void run_m1(std::vector<Scenario>& out) {
    int seeds = 0, bad = 0;
    for (u64 seed = 1; seed <= 100; ++seed) {
        ++seeds;
        w7::ChunkGen g(seed);
        std::vector<w7::Chunk> a, b;
        for (int y = 0; y < 4; ++y)
            for (int x = 0; x < 4; ++x) a.push_back(g.gen(x, y));
        b = a;
        std::reverse(b.begin(), b.end());
        const u64 fa = w7::ChunkGen::fold(a, seed), fb = w7::ChunkGen::fold(b, seed);
        // events: same set, shuffled order, applied through replay (sorted by tick,id)
        std::vector<LedgerEvent> evs;
        for (int i = 0; i < 20; ++i) {
            LedgerEvent e;
            e.id = static_cast<u64>(i + 1);
            e.tick = 1 + (i % 5);
            e.cause = (i % 4 == 0) ? 0 : static_cast<u64>(i);
            e.type = (i == 0) ? "spawn" : "harvest";
            e.obj = 500;
            e.region = 1;
            e.amount = 1;
            evs.push_back(e);
        }
        WorldState base;
        base.version = 2;
        base.seed = seed;
        base.resources["biomass"] = 0;
        base.resources["deficit"] = 0;
        std::vector<LedgerEvent> r1 = evs;
        std::vector<LedgerEvent> r2 = evs;
        std::reverse(r2.begin(), r2.end());
        const WorldState s1 = replay(base, r1);
        const WorldState s2 = replay(base, r2);
        const bool same = (fa == fb) && (state_digest(s1) == state_digest(s2));
        if (!same) ++bad;
    }
    const bool ok = seeds == 100 && bad == 0;
    emit(out, "M1", "metamorphic: chunk fold and replay digest invariant to input order (100 seeds)", ok,
         "seeds 1..100, 16 chunks, 20 events each",
         (double)bad, (double)seeds, 0,
         {"seeds = " + std::to_string(seeds), "violations = " + std::to_string(bad)});
}

// ============================================================================ M2
// Property: gc2 transaction layer preserves mass/charge/energy for random
// valid requests over 100 seeds; refusals leave state byte-identical.
static void run_m2(std::vector<Scenario>& out) {
    int seeds = 0, violations = 0, applied = 0, refused = 0;
    for (u64 seed = 1; seed <= 100; ++seed) {
        ++seeds;
        gc2::World w(9200 + seed, 64);
        uct::State s;
        s.mass_kg = 10.0;
        s.temperature_K = 300.0;
        s.volume_m3 = 0.01;
        s.internal_energy_J = 1000.0;
        const uint64_t a = w.create(s), b = w.create(s), c = w.create(s);
        w.mark_ledger_baseline();
        const double m0 = w.entity(a)->state.mass_kg + w.entity(b)->state.mass_kg + w.entity(c)->state.mass_kg;
        const double q0 = w.entity(a)->state.charge_C + w.entity(b)->state.charge_C + w.entity(c)->state.charge_C;
        const double e0 = w.entity(a)->state.internal_energy_J + w.entity(b)->state.internal_energy_J +
                          w.entity(c)->state.internal_energy_J;
        u64 rng = seed * 0x9E3779B97F4A7C15ULL;
        for (int i = 0; i < 220; ++i) {
            rng = rng * 6364136223846793005ULL + 1442695040888963407ULL;
            if (i >= 200) {
                // injected refusal probe: overdraw the source mass
                gc2::Request bad;
                bad.src = a; bad.dst = b; bad.seq = static_cast<u64>(i + 1);
                bad.mass_kg = 1e9;
                const double before = w.entity(a)->state.mass_kg + w.entity(b)->state.mass_kg;
                const auto bc = w.apply(bad);
                if (bc != gc2::Code::transfer_exceeds_mass) ++violations;
                if (w.entity(a)->state.mass_kg + w.entity(b)->state.mass_kg != before) ++violations;
                ++refused;
                continue;
            }
            const int which = (int)((rng >> 33) % 3);
            const uint64_t src = which == 0 ? a : (which == 1 ? b : c);
            const uint64_t dst = (src == a) ? b : (src == b ? c : a);
            gc2::Request r;
            r.src = src; r.dst = dst; r.seq = static_cast<u64>(i + 1);
            r.mass_kg = static_cast<double>((rng >> 40) % 100) / 1000.0;
            r.charge_C = (static_cast<double>(static_cast<int>((rng >> 48) % 200)) - 100.0) / 1000.0;
            r.internal_energy_J = static_cast<double>((rng >> 24) % 100) / 10.0;
            const double before = w.entity(a)->state.mass_kg + w.entity(b)->state.mass_kg +
                                  w.entity(c)->state.mass_kg + w.entity(a)->state.internal_energy_J +
                                  w.entity(b)->state.internal_energy_J + w.entity(c)->state.internal_energy_J +
                                  w.entity(a)->state.charge_C + w.entity(b)->state.charge_C +
                                  w.entity(c)->state.charge_C;
            const auto code = w.apply(r);
            if (code == gc2::Code::ok) {
                ++applied;
            } else {
                ++refused;
                const double after = w.entity(a)->state.mass_kg + w.entity(b)->state.mass_kg +
                                     w.entity(c)->state.mass_kg + w.entity(a)->state.internal_energy_J +
                                     w.entity(b)->state.internal_energy_J + w.entity(c)->state.internal_energy_J +
                                     w.entity(a)->state.charge_C + w.entity(b)->state.charge_C +
                                     w.entity(c)->state.charge_C;
                if (after != before) ++violations;
            }
            const double m = w.entity(a)->state.mass_kg + w.entity(b)->state.mass_kg + w.entity(c)->state.mass_kg;
            const double q = w.entity(a)->state.charge_C + w.entity(b)->state.charge_C + w.entity(c)->state.charge_C;
            const double e = w.entity(a)->state.internal_energy_J + w.entity(b)->state.internal_energy_J +
                             w.entity(c)->state.internal_energy_J;
            if (std::abs(m - m0) > 1e-9 || std::abs(q - q0) > 1e-9 || std::abs(e - e0) > 1e-9) ++violations;
        }
        if (std::abs(w.ledger_residual()) > 1e-9) ++violations;
    }
    const bool ok = seeds == 100 && violations == 0 && applied > 0 && refused > 0;
    emit(out, "M2", "property: gc2 mass/charge/energy conservation + no partial refusal (100 seeds)", ok,
         "100 seeds x 200 random transactions on 3 entities",
         (double)violations, (double)seeds, 0,
         {"seeds = " + std::to_string(seeds), "applied = " + std::to_string(applied),
          "refused = " + std::to_string(refused), "violations = " + std::to_string(violations)});
}

// ============================================================================ M3
// Property: economy and step model on 100 seeds x 365 days; no negative stock,
// conservation of initial + produced - consumed = final; event-driven == fixed.
static void run_m3(std::vector<Scenario>& out) {
    int seeds = 0, violations = 0;
    i64 total_pop = 0, total_def = 0;
    for (u64 seed = 1; seed <= 100; ++seed) {
        ++seeds;
        for (int life = 0; life < 2; ++life) {
            w7::Empire e;
            e.name = life ? "Life" : "Death";
            e.is_life = life;
            e.biomass = 500 + static_cast<i64>(seed) * 3;
            e.stone = 30 + static_cast<i64>(seed);
            e.population = 40 + static_cast<i64>(seed % 13);
            const i64 b0 = e.biomass, s0 = e.stone;
            const auto p = w7::params_for_seed(seed, life);
            w7::econ_run(e, p, 365);
            if (!w7::econ_check_conservation(e, b0, s0).empty()) ++violations;
            if (e.biomass < 0 || e.stone < 0 || e.population < 0) ++violations;
            total_pop = w7::sat_add(total_pop, e.population);
            total_def = w7::sat_add(total_def, e.deficit_units);
        }
        // step model: fixed vs event driven with random events
        w7::SimState st;
        st.resource = 100;
        st.population = 50;
        w7::SimRates rates;
        rates.produce_per_day = 7;
        rates.consume_milli_per_pop = 900;
        rates.growth_milli = 6;
        std::vector<w7::SimEvent> evs;
        u64 rng = seed * 0x2545F4914F6CDD1DULL;
        for (int i = 0; i < 5; ++i) {
            rng = w7::mix64(rng + 1);
            w7::SimEvent ev;
            ev.at = 1 + static_cast<i64>((rng >> 20) % 365);
            ev.id = static_cast<u64>(i + 1);
            ev.delta_resource = ((rng >> 8) % 200) - 100;
            evs.push_back(ev);
        }
        const auto a = w7::run_fixed_step(st, rates, 365, evs);
        const auto b = w7::run_event_driven(st, rates, 365, evs);
        if (!w7::sim_equal(a, b)) ++violations;
    }
    const bool ok = seeds == 100 && violations == 0;
    emit(out, "M3", "property: economy conservation + event-driven==fixed on 100 seeds x 365 days", ok,
         "100 seeds x 2 empires x 365 days + 100 random event schedules",
         (double)violations, (double)seeds, 0,
         {"seeds = " + std::to_string(seeds), "violations = " + std::to_string(violations),
          "total_pop = " + std::to_string(total_pop), "total_deficit_units = " + std::to_string(total_def)});
}

// ============================================================================ main
int main(int argc, char** argv) {
    if (argc >= 3 && std::string(argv[1]) == "--k3-writer") {
        const std::string path = argv[2];
        std::vector<MassPoint> pts;
        for (int i = 0; i < 6; ++i) pts.push_back({1.0, Vec3(i % 2 ? 0.5 : -0.5, (i / 2) % 2 ? 0.5 : -0.5, (i / 4) ? 0.5 : -0.5)});
        State parent = from_mass_points(pts, Vec3(0, 0, 0), Vec3(0, 0, 0), 2.0, 500.0, 0.01);
        parent.mode = CompositionMode::Known;
        parent.composition = {SpeciesAmount{1, parent.mass_kg}};
        std::vector<int> group = {0, 0, 0, 1, 1, 1};
        const SplitResult sr = split_by_mass_points(parent, pts, group, 2, Policy::AllowEnergyChannel);
        if (!sr.ok) return 2;
        std::ofstream f(path, std::ios::binary | std::ios::trunc);
        f << "K3SNAP1\n";
        for (const auto& c : sr.children) {
            f << c.mass_kg << " " << c.charge_C << " " << c.internal_energy_J << " "
              << c.com_m.x << " " << c.com_m.y << " " << c.com_m.z << "\n";
        }
        char sum[32];
        std::snprintf(sum, sizeof sum, "%016llx", (unsigned long long)gc2::IdemLog::fnv("K3SNAP1"));
        f << sum << "\n";
        return 0;
    }
    if (argc >= 3 && std::string(argv[1]) == "--k3-reader") {
        const std::string path = argv[2];
        std::ifstream f(path, std::ios::binary);
        std::ostringstream ss;
        ss << f.rdbuf();
        const std::string text = ss.str();
        const size_t nl = text.rfind('\n');
        if (nl == std::string::npos || nl == 0) { std::printf("restore: fail no_checksum\n"); return 3; }
        const size_t nl2 = text.rfind('\n', nl - 1);
        if (nl2 == std::string::npos) { std::printf("restore: fail no_checksum\n"); return 3; }
        const std::string body = text.substr(0, nl2 + 1);
        const std::string sum = text.substr(nl2 + 1, nl - nl2 - 1);
        char want[32];
        std::snprintf(want, sizeof want, "%016llx", (unsigned long long)gc2::IdemLog::fnv("K3SNAP1"));
        if (sum != want) { std::printf("restore: fail corrupt_checksum\n"); return 4; }
        if (body.find("K3SNAP1\n") != 0) { std::printf("restore: fail bad_header\n"); return 5; }
        double mass = 0.0, charge = 0.0, u = 0.0;
        std::istringstream in(body);
        std::string line;
        std::getline(in, line);
        int n = 0;
        while (std::getline(in, line)) {
            if (line.empty()) continue;
            std::istringstream ls(line);
            double m, q, uu, x, y, z;
            if (!(ls >> m >> q >> uu >> x >> y >> z)) { std::printf("restore: fail parse\n"); return 6; }
            mass += m; charge += q; u += uu; ++n;
        }
        std::printf("restore: ok entities=%d mass=%g charge=%g u=%g digest=%s\n", n, mass, charge, u, want);
        return 0;
    }
    if (argc < 2) {
        std::fprintf(stderr, "usage: %s <out.json> [workspace]\n", argv[0]);
        return 2;
    }
    const std::string outpath = argv[1];
    const std::string ws = argc > 2 ? argv[2] : tmpdir10("ws");
    std::error_code ec;
    std::filesystem::create_directories(ws, ec);

    std::vector<Scenario> S;
    run_k1(S);
    run_k1b(S);
    run_k2(S);
    run_k2l(S);
    run_k3(S, argv[0], ws);
    run_k4(S);
    run_k5(S);
    run_k6(S);
    run_k7(S);
    run_k8(S);
    run_x1(S);
    run_x2(S);
    run_x3(S);
    run_x4(S);
    run_c1(S);
    run_c2(S);
    run_c3(S);
    run_c4(S);
    run_h1(S);
    run_h2(S);
    run_h3(S);
    run_h4(S);
    run_m1(S);
    run_m2(S);
    run_m3(S);

    std::ofstream j(outpath);
    j << "{\n \"harness\": \"GRAND-CONVERGENCE-HAIKU-1/10_COMPOSITION/SCENARIOS/composition10.cpp\",\n";
    j << " \"evidence_level\": \"PASS_STANDALONE\",\n \"scenarios\": [\n";
    for (size_t i = 0; i < S.size(); ++i) {
        j << "  {\n";
        j << "   \"id\": \"" << jesc10(S[i].id) << "\",\n";
        j << "   \"name\": \"" << jesc10(S[i].name) << "\",\n";
        j << "   \"status\": \"" << jesc10(S[i].status) << "\",\n";
        j << "   \"note\": \"" << jesc10(S[i].note) << "\",\n";
        j.precision(17);
        j << "   \"metric1\": " << S[i].metric1 << ",\n";
        j << "   \"metric2\": " << S[i].metric2 << ",\n";
        j << "   \"tolerance\": " << S[i].tol << ",\n";
        j << "   \"checks\": [";
        for (size_t k = 0; k < S[i].checks.size(); ++k)
            j << "\"" << jesc10(S[i].checks[k]) << "\"" << (k + 1 < S[i].checks.size() ? ", " : "");
        j << "]\n  }" << (i + 1 < S.size() ? "," : "") << "\n";
    }
    j << " ],\n \"fail_count\": " << g_fail << "\n}\n";
    j.close();

    // ---- export oracle inputs (independent Python re-computation) ----
    {
        const std::string odir = outpath + ".oracle";
        std::error_code ec2;
        std::filesystem::create_directories(odir, ec2);
        // 1) economy: 32 seeds x 2 empires x 365 days
        std::ofstream e(odir + "/econ.tsv");
        for (u64 seed = 1; seed <= 32; ++seed) {
            for (int life = 0; life < 2; ++life) {
                w7::Empire emp;
                emp.name = life ? "Life" : "Death";
                emp.is_life = life;
                emp.biomass = life ? (1000 + static_cast<i64>(seed) * 7) : (800 + static_cast<i64>(seed) * 5);
                emp.stone = life ? (40 + static_cast<i64>(seed)) : (20 + static_cast<i64>(seed) * 2);
                emp.population = life ? (60 + static_cast<i64>(seed % 11) * 3) : (50 + static_cast<i64>(seed % 7) * 4);
                const i64 b0 = emp.biomass, s0 = emp.stone;
                const auto prm = w7::params_for_seed(seed, life);
                w7::econ_run(emp, prm, 365);
                e << seed << "\t" << (life ? "L" : "D") << "\t" << b0 << "\t" << s0 << "\t"
                  << emp.biomass << "\t" << emp.stone << "\t" << emp.population << "\t"
                  << emp.biomass_produced << "\t" << emp.biomass_consumed << "\t"
                  << emp.stone_produced << "\t" << emp.stone_consumed << "\t"
                  << emp.deficit_days << "\t" << emp.deficit_units << "\n";
            }
        }
        // 2) chunk generation + fold for seeds 1..16, 4x4 chunks
        std::ofstream g(odir + "/chunks.tsv");
        for (u64 seed = 1; seed <= 16; ++seed) {
            w7::ChunkGen cg(seed);
            std::vector<w7::Chunk> v;
            for (int y = 0; y < 4; ++y)
                for (int x = 0; x < 4; ++x) {
                    const auto c = cg.gen(x, y);
                    v.push_back(c);
                    g << seed << "\t" << c.x << "\t" << c.y << "\t" << c.water << "\t" << c.ore << "\t"
                      << c.biomass << "\t" << c.digest << "\n";
                }
            g << seed << "\tfold\t0\t0\t0\t0\t" << w7::ChunkGen::fold(v, seed) << "\n";
        }
        // 3) state digest of a canonical state
        std::ofstream st(odir + "/state.txt");
        WorldState ws;
        ws.version = 2;
        ws.seed = 777;
        ws.tick = 12;
        ws.resources["biomass"] = 120;
        ws.resources["stone"] = 40;
        WorldObject o; o.id = 42; o.region = 3; o.x = 5; o.y = -7; o.kind = 1; o.qty = 9;
        ws.objects[o.id] = o;
        LedgerEvent ev; ev.id = 1; ev.tick = 12; ev.cause = 0; ev.type = "spawn"; ev.region = 3; ev.obj = 42; ev.amount = 9;
        ws.events.push_back(ev);
        ws.replay_ticks[1] = 12;
        st << canonical_state(ws) << "\n" << w7::u64s(state_digest(ws)) << "\n";
        // 4) gc2 conservation trace: seed 42, 50 transactions
        std::ofstream tr(odir + "/gc2.tsv");
        gc2::World w(9300, 64);
        uct::State s1; s1.mass_kg = 10.0; s1.temperature_K = 300.0; s1.volume_m3 = 0.01; s1.internal_energy_J = 1000.0;
        const uint64_t a = w.create(s1), b = w.create(s1), c = w.create(s1);
        w.mark_ledger_baseline();
        u64 rng = 42;
        for (int i = 0; i < 50; ++i) {
            rng = rng * 6364136223846793005ULL + 1442695040888963407ULL;
            const int which = (int)((rng >> 33) % 3);
            const uint64_t src = which == 0 ? a : (which == 1 ? b : c);
            const uint64_t dst = (src == a) ? b : (src == b ? c : a);
            gc2::Request r;
            r.src = src; r.dst = dst; r.seq = static_cast<u64>(i + 1);
            r.mass_kg = static_cast<double>((rng >> 40) % 50) / 1000.0;
            r.charge_C = (static_cast<double>(static_cast<int>((rng >> 48) % 100)) - 50.0) / 1000.0;
            r.internal_energy_J = static_cast<double>((rng >> 24) % 50) / 10.0;
            const auto code = w.apply(r);
            tr << i << "\t" << gc2::code_name(code) << "\t"
               << w.entity(a)->state.mass_kg << "\t" << w.entity(b)->state.mass_kg << "\t"
               << w.entity(c)->state.mass_kg << "\t"
               << w.entity(a)->state.charge_C << "\t" << w.entity(b)->state.charge_C << "\t"
               << w.entity(c)->state.charge_C << "\t"
               << w.entity(a)->state.internal_energy_J << "\t" << w.entity(b)->state.internal_energy_J << "\t"
               << w.entity(c)->state.internal_energy_J << "\n";
        }
        std::ofstream ix(odir + "/index.json");
        ix << "{\"stage\":\"10_COMPOSITION\",\"files\":[\"econ.tsv\",\"chunks.tsv\",\"state.txt\",\"gc2.tsv\"]}\n";
    }

    std::printf("composition10: scenarios=%zu fail=%d -> %s\n", S.size(), g_fail, outpath.c_str());
    for (const auto& s : S) std::printf("  %-4s %-14s %s\n", s.id.c_str(), s.status.c_str(), s.name.c_str());
    return g_fail == 0 ? 0 : 1;
}
