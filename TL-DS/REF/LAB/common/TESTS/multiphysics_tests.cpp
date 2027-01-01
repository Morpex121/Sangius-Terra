// GRAND-CONVERGENCE-HAIKU-1 · TESTS/multiphysics_tests.cpp · 03_MULTIPHYSICS
// CPU-only tests over the REAL headers uct.hpp, em_core.hpp, thermo_cycle.hpp
// and the stage-03 header SOURCE/multiphysics.hpp.
//
// Usage: multiphysics_tests <results.json> [oracle-inputs.json] [channels-table.json]
// Exit 0 if all tests PASS, 1 otherwise.
#include "multiphysics.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

using namespace uct;

struct TestOut {
    std::string id, name, verdict, detail;
};

static std::vector<TestOut> g_tests;
static int g_fail = 0;

static std::string esc(const std::string& s) {
    std::string r;
    for (char c : s) {
        switch (c) {
            case '"': r += "\\\""; break;
            case '\\': r += "\\\\"; break;
            case '\n': r += "\\n"; break;
            case '\r': r += "\\r"; break;
            case '\t': r += "\\t"; break;
            default: r.push_back(c);
        }
    }
    return r;
}
static std::string num(double x) {
    char b[64];
    std::snprintf(b, sizeof b, "%.17g", x);
    return b;
}
static void add(const std::string& id, const std::string& name, bool ok, const std::string& detail) {
    TestOut t{id, name, ok ? "PASS" : "FAIL", detail};
    if (!ok) ++g_fail;
    g_tests.push_back(t);
    std::printf("[%s] %s — %s\n", t.verdict.c_str(), id.c_str(), detail.c_str());
}

// ------------------------------------------------------------------ K1 / K1b / K2 repro
struct K1Res {
    double balance = 0, closure = 0, circuit_res = 0, T_end = 0, p_end = 0, W_ext = 0, E_stop = 0,
           Qrej = 0, Qout = 0, mv = 0, x = 0, v = 0, E_source = 0;
    bool refused = false; std::string reason;
};

static K1Res run_k1() {
    K1Res r;
    thermo::Params P;
    P.piston_drag = 0.0;
    thermo::State S = thermo::make_state(P, 0.020, 0.0, 293.15, P.x_min, 0.0);
    em::Circuit C; C.R = 20.0;
    const double dt = 0.01;
    const int N = 8000;
    double max_closure = 0.0, max_circuit_residual = 0.0;
    double dE_circ = 0.0, dE_thermo = 0.0, E_source = 0.0;
    double Qrej = 0.0, Qout = 0.0, Wext = 0.0, Estop = 0.0, Edrag = 0.0, Qstop = 0.0;
    const double T_before = thermo::temperature_of(P, S);
    (void)T_before;
    for (int i = 0; i < N; ++i) {
        const double Vsrc = (i < N * 3 / 4) ? 120.0 : 0.0;
        const auto cr = em::circuit_step(C, dt, Vsrc);
        if (!cr.ok) { r.refused = true; r.reason = "circuit"; break; }
        max_circuit_residual = std::max(max_circuit_residual, std::abs(cr.residual));
        dE_circ += cr.dE_stored; E_source += cr.dE_source;
        const auto before = S;
        const double et0 = thermo::total_energy(P, S);
        const auto st = thermo::step(P, S, dt, std::max(0.0, cr.dE_joule), 0.0);
        if (!st.ok) { r.refused = true; r.reason = st.reason; break; }
        dE_thermo += thermo::total_energy(P, S) - et0;
        Qrej += st.Q_rejected_hi; Qout += st.Q_out; Wext += st.W_ext;
        Estop += st.E_stop; Edrag += st.E_drag; Qstop += st.Q_stop;
        max_closure = std::max(max_closure, std::abs(thermo::closure(P, before, S)));
    }
    const double rhs = E_source - Qrej - Qout - Wext - Edrag - Estop + Qstop;
    r.balance = (dE_circ + dE_thermo) - rhs;
    r.closure = max_closure; r.circuit_res = max_circuit_residual;
    r.T_end = thermo::temperature_of(P, S); r.p_end = thermo::pressure(P, S);
    r.W_ext = Wext; r.E_stop = Estop; r.Qrej = Qrej; r.Qout = Qout; r.mv = S.m_v;
    r.x = S.x; r.v = S.v; r.E_source = E_source;
    return r;
}

struct K1bRes { double balance = 0, closure = 0, T_end = 0, Qout = 0, W_ext = 0, E_stop = 0; bool bad = false; };

static K1bRes run_k1b() {
    K1bRes r;
    thermo::Params P;
    thermo::State S = thermo::make_state(P, 0.020, 0.0, 400.0, 0.10, 0.0);
    em::Circuit C; C.R = 20.0;
    const double dt = 0.01; const int N = 2000;
    const double E0 = thermo::total_energy(P, S) + em::circuit_stored(C);
    double Qcool = 0.0, closure = 0.0;
    for (int i = 0; i < N; ++i) {
        const auto cr = em::circuit_step(C, dt, 0.0);
        if (!cr.ok) { r.bad = true; break; }
        const auto before = S;
        const auto st = thermo::step(P, S, dt, 0.0, 5.0 * dt);
        if (!st.ok) { r.bad = true; break; }
        Qcool += st.Q_out;
        closure = std::max(closure, std::abs(thermo::closure(P, before, S)));
    }
    const double dE = thermo::total_energy(P, S) + em::circuit_stored(C) - E0;
    r.balance = dE + Qcool + S.W_ext + S.E_stop + S.E_drag;
    r.closure = closure; r.T_end = thermo::temperature_of(P, S);
    r.Qout = Qcool; r.W_ext = S.W_ext; r.E_stop = S.E_stop;
    return r;
}

struct K2Res { double balance = 0, mass_defect = 0, charge_tot = 0, mass_tot = 0; bool ok = false; };

static K2Res run_k2() {
    K2Res r;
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
    if (!sr.ok) return r;
    const double g = 9.80665, T = 0.5;
    double E0 = 0.0, E1 = 0.0;
    for (const auto& c : sr.children) {
        r.mass_tot += c.mass_kg; r.charge_tot += c.charge_C;
        const double z0 = c.com_m.z, m_i = c.mass_kg, U0 = c.internal_energy_J;
        E0 += U0 + m_i * g * z0;
        const double vz = -g * T;
        const double z = z0 - 0.5 * g * T * T;
        E1 += U0 + 0.5 * m_i * vz * vz + m_i * g * z;
    }
    r.balance = E1 - E0;
    const Defects df = audit(parent, sr.children);
    r.mass_defect = df.mass;
    r.ok = true;
    return r;
}

// ------------------------------------------------------------------ main
int main(int argc, char** argv) {
    const std::string out_path = argc > 1 ? argv[1] : "results.json";
    const std::string oracle_path = argc > 2 ? argv[2] : "";
    const std::string channels_path = argc > 3 ? argv[3] : "";

    // ---- T01/T02/T03: K1/K1b/K2 reproduction (exact expected values from stage 02)
    {
        const K1Res r = run_k1();
        const bool ok = !r.refused &&
            std::abs(r.T_end - 376.149787864) < 1e-6 &&
            std::abs(r.W_ext - 98.0271990092) < 1e-6 &&
            std::abs(r.E_stop - 34833.2020899) < 1e-5 &&
            std::abs(r.balance) < 1e-8 && r.closure < 1e-10 && r.circuit_res < 1e-12 &&
            std::abs(r.Qrej) < 1e-9 && std::abs(r.Qout) < 1e-9;
        add("T01", "K1 electricity->heat->phase->pressure->work->cooling reproduces stage-02 numbers",
            ok, "T_end=" + num(r.T_end) + " W_ext=" + num(r.W_ext) + " E_stop=" + num(r.E_stop) +
                " balance=" + num(r.balance) + " closure=" + num(r.closure) + " refused=" + (r.refused ? r.reason : "no"));
    }
    {
        const K1bRes r = run_k1b();
        const bool ok = !r.bad && std::abs(r.T_end - 382.283545328) < 1e-6 &&
            std::abs(r.Qout - 100.0) < 1e-6 && std::abs(r.W_ext + 68.1781566773) < 1e-5 &&
            std::abs(r.E_stop - 964.110729208) < 1e-5 && std::abs(r.balance) < 1e-8 && r.closure < 1e-10;
        add("T02", "K1b cooling with explicit sink channel reproduces stage-02 numbers", ok,
            "T_end=" + num(r.T_end) + " Q_out=" + num(r.Qout) + " W_ext=" + num(r.W_ext) +
            " E_stop=" + num(r.E_stop) + " balance=" + num(r.balance));
    }
    {
        const K2Res r = run_k2();
        const bool ok = r.ok && std::abs(r.balance) < 1e-9 && r.mass_defect < 1e-12 &&
                        std::abs(r.charge_tot - 2.0) < 1e-12 && std::abs(r.mass_tot - 6.0) < 1e-12;
        add("T03", "K2 split->free fall reproduces stage-02 numbers", ok,
            "dE=" + num(r.balance) + " mass_defect=" + num(r.mass_defect) +
            " charge=" + num(r.charge_tot) + " mass=" + num(r.mass_tot));
    }

    // ---- T04: SI dimensions and absolute temperature
    {
        bool ok = true;
        std::string d;
        const double KE = 1.0 / (4.0 * em::PI * em::EPS0);
        ok = ok && std::abs(KE - 8.9875517923e9) < 1e-3 * 8.9875517923e9;
        d += "K_E=" + num(KE);
        em::Circuit c; c.L = 1.0; c.I = 1.0;
        ok = ok && std::abs(em::circuit_stored(c) - 0.5) < 1e-15;
        d += " E_L=" + num(em::circuit_stored(c)) + " J";
        c = em::Circuit{}; c.C = 1.0; c.q = 1.0;
        ok = ok && std::abs(em::circuit_stored(c) - 0.5) < 1e-15;
        d += " E_C=" + num(em::circuit_stored(c)) + " J";
        thermo::Params P;
        thermo::State S = thermo::make_state(P, 0.019, 0.001, 373.0, 0.1, 0.0);
        const double p_expected = 0.001 * P.R_v * 373.0 / (P.piston_area * 0.1);
        ok = ok && std::abs(thermo::pressure(P, S) - p_expected) < 1e-9 * p_expected;
        d += " p=" + num(thermo::pressure(P, S)) + " Pa (expected " + num(p_expected) + ")";
        const double T_implied = thermo::temperature_of(P, S);
        ok = ok && std::abs(T_implied - 373.0) < 1e-9;
        d += " T_from_U=" + num(T_implied) + " K";
        add("T04", "SI dimensions: K_E, stored L/C energy, ideal-gas pressure, absolute T from U", ok, d);
    }

    // ---- T05: absolute temperature window, zero mass, NaN/Inf/negative inputs
    {
        bool ok = true; std::string d;
        thermo::Params P;
        thermo::State zero = thermo::make_state(P, 0.0, 0.0, 293.15, 0.1, 0.0);
        const auto r_zero = thermo::step(P, zero, 0.01, 1.0, 0.0);
        ok = ok && !r_zero.ok && r_zero.reason == "zero_mass";
        d += "zero_mass=" + r_zero.reason;
        thermo::State low = thermo::make_state(P, 0.02, 0.0, 250.0, 0.1, 0.0);
        const auto r_low = thermo::step(P, low, 0.01, 0.0, 0.0);
        ok = ok && !r_low.ok && r_low.reason == "state_below_window";
        d += " low=" + r_low.reason;
        thermo::State high = thermo::make_state(P, 0.02, 0.0, 700.0, 0.1, 0.0);
        const auto r_high = thermo::step(P, high, 0.01, 0.0, 0.0);
        ok = ok && !r_high.ok && r_high.reason == "state_above_window";
        d += " high=" + r_high.reason;
        thermo::State s = thermo::make_state(P, 0.02, 0.0, 300.0, 0.1, 0.0);
        const auto before = s;
        const auto r_nan = thermo::step(P, s, std::nan(""), 0.0, 0.0);
        ok = ok && !r_nan.ok && r_nan.reason == "bad_dt" && s.U == before.U;
        d += " nan_dt=" + r_nan.reason;
        const auto r_inf = thermo::step(P, s, 0.01, INFINITY, 0.0);
        ok = ok && !r_inf.ok && r_inf.reason == "invalid_state";
        d += " inf_Q=" + r_inf.reason;
        const auto r_neg = thermo::step(P, s, 0.01, -1.0, 0.0);
        ok = ok && !r_neg.ok && r_neg.reason == "negative_heat";
        d += " neg_Q=" + r_neg.reason;
        em::Circuit c; c.R = 1.0;
        const auto cr = em::circuit_step(c, 0.0, 1.0);
        ok = ok && !cr.ok;
        d += " circuit_dt0_refused";
        auto mats = mp::make_materials();
        std::string e;
        const double hbad = mp::phase_enthalpy(mats["Water"], -1.0, &e);
        ok = ok && e == "temperature_nonpositive" && hbad == 0.0;
        d += " phase_T<=0=" + e;
        add("T05", "absolute temperature window, zero mass, NaN/Inf/negative heat refused atomically", ok, d);
    }

    // ---- T06: stiff RK4 (em::loop_step sub-stepping) and refusal above ratio 32
    {
        bool ok = true; std::string d;
        em::LoopInDipole l; l.L = 1e-4; l.R = 0.1; l.mp = 0.1; l.x = 0.5; l.v = 0.0; l.I = 1.0;
        const double dt = 0.01; // dt*R/L = 10 > 0.5, < 32
        auto rep = em::loop_step(l, dt, [](double) { return 0.0; });
        const double exact = std::exp(-l.R * dt / l.L);
        const double relI = std::abs(l.I - exact) / exact;
        ok = ok && rep.ok && relI < 1e-2 && std::abs(rep.residual) < 1e-5;
        d += "stiff_ratio=10 I=" + num(l.I) + " exact=" + num(exact) + " rel=" + num(relI) +
             " residual=" + num(rep.residual);
        // explicit RK4 one-step amplification for x = dt*R/L = 3
        const double x = 3.0;
        const double rk4_amp = 1.0 - x + x * x / 2.0 - x * x * x / 6.0 + x * x * x * x / 24.0;
        ok = ok && std::abs(rk4_amp) > 1.0;
        d += " explicit_rk4_amp(x=3)=" + num(rk4_amp);
        em::LoopInDipole l2; l2.L = 1e-5; l2.R = 0.1; l2.mp = 0.1; l2.x = 0.5; l2.I = 1.0;
        auto rep2 = em::loop_step(l2, 0.01, [](double) { return 0.0; }); // ratio 100 > 32
        ok = ok && !rep2.ok;
        d += " ratio100_refused=" + std::string(rep2.ok ? "false" : "true");
        add("T06", "stiff RK4: em::loop_step sub-steps for dt*R/L>0.5, refuses >32, explicit RK4 would grow", ok, d);
    }

    // ---- T07: double counting of Joule heat / mechanical work
    {
        thermo::Params P; P.piston_drag = 0.0;
        thermo::State S = thermo::make_state(P, 0.02, 0.0, 300.0, 0.1, 0.0);
        em::Circuit C; C.R = 20.0; C.L = 0.01; C.I = 0.0;
        mp::Coupled cp; cp.init(P, S, C);
        double maxres = 0.0;
        for (int i = 0; i < 500; ++i) {
            if (!cp.step(0.01, 120.0, 0.0, 0.0)) break;
            maxres = std::max(maxres, std::abs(cp.ledger_residual()));
        }
        const double e0 = cp.closed_energy() - cp.PE_J;
        // the ledger identity must close with the Joule heat counted ONCE
        const bool ok = maxres < 1e-9 && cp.ch.em_joule_J > 0.0 && cp.ch.heat_in_J > 0.0 &&
                        std::abs(cp.ch.heat_in_J - cp.ch.em_joule_J) < 1e-6;
        add("T07", "Joule heat is booked exactly once into thermo; closed_energy+outflow invariant",
            ok, "steps=" + std::to_string(cp.ch.steps) + " E_joule=" + num(cp.ch.em_joule_J) +
                " Q_in=" + num(cp.ch.heat_in_J) + " max_residual=" + num(maxres) +
                " E_closed=" + num(e0));
    }

    // ---- T08: reaction table sources, stoichiometry, markers
    {
        auto tab = mp::make_reaction_table();
        bool ok = tab.species.size() == 12 && tab.reactions.size() == 7;
        std::string d = "species=" + std::to_string(tab.species.size()) + " reactions=" + std::to_string(tab.reactions.size());
        for (auto& [id, r] : tab.reactions) {
            std::string why;
            const bool v = mp::validate_reaction(tab, r, why);
            ok = ok && v && !r.source.empty() && !r.kind.empty() && !r.limiting_note.empty();
            if (!v) d += " invalid:" + std::to_string(id) + ":" + why;
        }
        ok = ok && tab.reactions.at(3).synthetic && tab.reactions.at(4).synthetic &&
             !tab.reactions.at(1).synthetic && !tab.reactions.at(2).synthetic;
        d += " synthetic={CH4:1,Coal:1,Fe:0,Cu:0}";
        add("T08", "reaction table: explicit stoichiometry, dH, limiting note, source and SYNTHETIC markers", ok, d);
    }

    // ---- T09: limiting reactant, atomic refusal
    {
        auto tab = mp::make_reaction_table();
        std::map<int, double> inv{{4, 1.0}, {2, 1.5}};
        mp::ReactionChannels ch;
        auto r = mp::react(tab, *tab.find_reaction(3), inv, 0.75, ch);
        const bool ok1 = r.ok && r.limiting_species == 2 && std::abs(r.limiting_extent_mol - 0.75) < 1e-12 &&
                         std::abs(r.extent_mol - 0.75) < 1e-12 && std::abs(r.energy_J - 0.75 * 802292.0) < 1e-6 &&
                         std::abs(ch.chemical_J + r.energy_J) < 1e-9 &&
                         std::abs(ch.heat_released_J - r.energy_J) < 1e-9;
        auto inv_before = inv;
        auto bad = mp::react(tab, *tab.find_reaction(3), inv, 0.76, ch);
        const bool ok2 = !bad.ok && bad.code == "extent_exceeds_limiting_reactant" && inv == inv_before;
        auto bad2 = mp::react(tab, *tab.find_reaction(3), inv, std::nan(""), ch);
        const bool ok3 = !bad2.ok && inv == inv_before;
        const bool ok = ok1 && ok2 && ok3;
        add("T09", "limiting reactant (O2) caps extent; over-request and NaN refused atomically", ok,
            "limiting=" + std::to_string(r.limiting_species) + " extent=" + num(r.extent_mol) +
            " energy=" + num(r.energy_J) + " over=" + bad.code);
    }

    // ---- T10: closed oxygen balance (combustion + iron + copper + electrolysis)
    {
        auto tab = mp::make_reaction_table();
        bool ok = true; std::string d;
        struct Case { int rid; std::map<int, double> inv; double x; };
        std::vector<Case> cases = {
            {3, {{4, 1.0}, {2, 2.0}}, 1.0},
            {1, {{1, 4.0}, {2, 3.0}}, 1.0},
            {2, {{9, 2.0}, {2, 1.0}}, 1.0},
            {7, {{7, 1.0}}, 1.0},
        };
        for (auto& c : cases) {
            mp::ReactionChannels ch;
            auto r = mp::react(tab, *tab.find_reaction(c.rid), c.inv, c.x, ch);
            const bool good = r.ok && std::abs(r.oxygen_atoms_before - r.oxygen_atoms_after) < 1e-12 &&
                              r.element_balance_residual < 1e-12 && r.charge_balance_residual < 1e-12 &&
                              std::abs(r.mass_before_kg - r.mass_after_kg) < 1e-12;
            ok = ok && good;
            d += "R" + std::to_string(c.rid) + ":O " + num(r.oxygen_atoms_before) + "->" +
                 num(r.oxygen_atoms_after) + " E=" + num(r.energy_J) + " ";
        }
        add("T10", "closed oxygen/element/charge/mass balance for combustion, Fe, Cu, electrolysis", ok, d);
    }

    // ---- T11: iron oxidation and conductivity change (catalog values)
    {
        auto tab = mp::make_reaction_table();
        std::map<int, double> inv{{1, 4.0}, {2, 3.0}};
        mp::ReactionChannels ch;
        auto r = mp::react(tab, *tab.find_reaction(1), inv, 1.0, ch);
        const bool okFe = r.ok && std::abs(r.energy_J - 1648400.0) < 1e-6 &&
                          std::abs(r.mass_before_kg - r.mass_after_kg) < 1e-12 &&
                          std::abs(inv[3] - 2.0) < 1e-12 && inv[1] < 1e-12 && inv[2] < 1e-12;
        // catalog conductivity: NativeCopper elec=100, ChemTuning OxidationConductivityLoss=0.1
        const double elec = 100.0;
        const double sigma0 = mp::oxidized_conductivity(elec, 0.0);
        const double sigma1 = mp::oxidized_conductivity(elec, 1.0);
        const double iron_elec = 0.0; // catalog StarIron elec=0, no invented value
        const bool okSig = std::abs(sigma0 - 100.0) < 1e-12 && std::abs(sigma1 - 90.0) < 1e-12 &&
                           std::abs(mp::oxidized_conductivity(iron_elec, 1.0)) < 1e-12 &&
                           std::isnan(mp::oxidized_conductivity(elec, 1.1));
        add("T11", "iron oxidation 4Fe+3O2->2Fe2O3 energy/mass; conductivity loss 0.1 per oxidation (catalog)",
            okFe && okSig, "Fe_energy=" + num(r.energy_J) + " mass " + num(r.mass_before_kg) + "->" +
            num(r.mass_after_kg) + " sigma(Cu,0->1)=" + num(sigma0) + "->" + num(sigma1) +
            " sigma(StarIron elec=0)=" + num(iron_elec));
    }

    // ---- T12: melting/freezing and latent heat (catalog Water/Ice/StarIron)
    {
        auto mats = mp::make_materials();
        const auto& w = mats["Water"];
        const double m = 1.0;
        const double T0 = 250.0, T1 = 300.0;
        const double h0 = mp::phase_enthalpy(w, T0);
        const double h1 = mp::phase_enthalpy(w, T1);
        const double Q_expected = w.cp_solid * (w.T_melt_K - T0) + w.L_fusion + w.cp_liquid * (T1 - w.T_melt_K);
        const double Q = m * (h1 - h0);
        const double Tback = mp::phase_temperature(w, h1);
        const double L_at_300 = m * mp::phase_latent_specific(w, h1);
        // freeze back: same heat released
        const double Q_freeze = m * (mp::phase_enthalpy(w, T1) - mp::phase_enthalpy(w, T0));
        const bool ok = std::abs(Q - Q_expected) < 1e-9 * Q_expected &&
                        std::abs(Tback - T1) < 1e-9 &&
                        std::abs(L_at_300 - w.L_fusion) < 1e-9 &&
                        std::abs(Q_freeze - Q) < 1e-9 * Q;
        // plateau: T stays T_melt while h in [h_melt, h_melt+L]
        const double h_melt = w.cp_solid * w.T_melt_K;
        const double T_plateau = mp::phase_temperature(w, h_melt + 0.5 * w.L_fusion);
        const bool okp = std::abs(T_plateau - w.T_melt_K) < 1e-12;
        const auto& fe = mats["StarIron"];
        const double hFe_melt = fe.cp_solid * fe.T_melt_K;
        const double TFe_plateau = mp::phase_temperature(fe, hFe_melt + 0.5 * fe.L_fusion);
        const bool okFe = std::abs(TFe_plateau - fe.T_melt_K) < 1e-12 && fe.L_fusion == 356000.0;
        add("T12", "melting/freezing, latent heat and plateau from catalog values (Water, StarIron)",
            ok && okp && okFe, "Q(250->300,1kg)=" + num(Q) + " expected=" + num(Q_expected) +
            " L_at_300=" + num(L_at_300) + " plateau T=" + num(T_plateau) + " Fe_plateau=" + num(TFe_plateau));
    }

    // ---- T13: pressure and gas closure (thermo_cycle)
    {
        thermo::Params P;
        thermo::State s = thermo::make_state(P, 0.019, 0.001, 400.0, 0.1, 0.0);
        const double p1 = thermo::pressure(P, s);
        const double p_expected = s.m_v * P.R_v * s.T / (P.piston_area * s.x);
        const double closure = thermo::closure(P, s, s);
        // one heating step, closure exact, phase at fixed U
        const auto before = s;
        const auto st = thermo::step(P, s, 0.01, 100.0, 0.0);
        const double cl = thermo::closure(P, before, s);
        const bool ok = st.ok && std::abs(p1 - p_expected) < 1e-12 * p_expected &&
                        std::abs(closure) < 1e-15 && std::abs(cl) < 1e-12 &&
                        std::abs(s.m_l + s.m_v - 0.020) < 1e-15;
        add("T13", "pressure p=m_v R_v T/V and gas/mass closure; thermo ledger closes on a heating step",
            ok, "p=" + num(p1) + " expected=" + num(p_expected) + " closure=" + num(cl) +
            " m_tot=" + num(s.m_l + s.m_v));
    }

    // ---- T14: gravity contract on/off and work split
    {
        bool ok = true; std::string d;
        thermo::Params P; P.piston_drag = 0.0;
        thermo::State S = thermo::make_state(P, 0.02, 0.0, 320.0, 0.1, 0.0);
        em::Circuit C; C.R = 20.0;
        // off
        mp::Coupled off; off.init(P, S, C); off.gravity_on = false;
        for (int i = 0; i < 200; ++i) if (!off.step(0.01, 120.0, 0.0, 0.0)) { ok = false; break; }
        ok = ok && off.ch.gravity_J == 0.0 && off.PE_J == 0.0 && std::abs(off.ledger_residual()) < 1e-9;
        d += "off: grav=" + num(off.ch.gravity_J) + " res=" + num(off.ledger_residual());
        // on: load 5 kg on a 0.01 m^2 piston -> +4903.3 Pa
        mp::Coupled on; on.init(P, S, C); on.gravity_on = true; on.load_mass_kg = 5.0;
        double maxres = 0.0;
        for (int i = 0; i < 400; ++i) {
            if (!on.step(0.01, 120.0, 0.0, 0.0)) { ok = false; break; }
            maxres = std::max(maxres, std::abs(on.ledger_residual()));
        }
        const double expected_pe = 5.0 * on.g * (on.th.x - on.x_ref);
        const bool split_ok = std::abs(on.PE_J - expected_pe) < 1e-12 &&
                              std::abs(on.ch.gravity_J - (on.PE_J - 0.0)) < 1e-9;
        ok = ok && maxres < 1e-9 && on.ch.gravity_J != 0.0 && split_ok;
        d += " on: grav=" + num(on.ch.gravity_J) + " PE=" + num(on.PE_J) +
             " expected=" + num(expected_pe) + " res=" + num(maxres) +
             " p_ext_eff=" + num(on.effective_params().p_ext);
        // a hot state lifts the same load: gravity_J and PE must be positive and equal
        thermo::State Sh = thermo::make_state(P, 0.020, 0.0, 500.0, 0.1, 0.0);
        mp::Coupled lift; lift.init(P, Sh, C); lift.gravity_on = true; lift.load_mass_kg = 5.0;
        double liftres = 0.0;
        for (int i = 0; i < 400; ++i) {
            if (!lift.step(0.01, 120.0, 0.0, 0.0)) { ok = false; break; }
            liftres = std::max(liftres, std::abs(lift.ledger_residual()));
        }
        const bool lift_ok = liftres < 1e-9 && lift.ch.gravity_J > 0.0 &&
                             std::abs(lift.PE_J - lift.ch.gravity_J) < 1e-9;
        ok = ok && lift_ok;
        d += " lift: grav=" + num(lift.ch.gravity_J) + " PE=" + num(lift.PE_J) + " res=" + num(liftres);
        add("T14", "gravity off -> zero channel/PE; gravity on -> dPE=gravity_J, ledger closes", ok, d);
    }

    // ---- T15: EM L0-L2 (no Maxwell L3)
    {
        bool ok = true; std::string d;
        em::V3 r{1, 0, 0};
        const double E = em::efield_point(r, em::V3{0, 0, 0}, 1.0).x;
        ok = ok && std::abs(E - em::K_E) < 1e-9 * em::K_E;
        d += "E(1C,1m)=" + num(E);
        em::Charge a{1.0, em::V3{0, 0, 0}, em::V3{}, 1.0};
        em::Charge b{1.0, em::V3{1, 0, 0}, em::V3{}, 1.0};
        std::vector<em::Charge> cs{a, b};
        const double U = em::electrostatic_energy(cs);
        ok = ok && std::abs(U - em::K_E) < 1e-9 * em::K_E;
        d += " U_pair=" + num(U);
        const em::V3 F = em::lorentz_force(1.0, em::V3{1, 0, 0}, em::V3{0, 1, 0}, em::V3{0, 0, 1});
        ok = ok && std::abs(F.x - 2.0) < 1e-15 && std::abs(F.y) < 1e-15 && std::abs(F.z) < 1e-15;
        d += " F_Lorentz=" + num(F.x) + "," + num(F.y) + "," + num(F.z);
        em::LoopInDipole l; l.L = 1e-3; l.R = 0.1; l.mp = 0.1; l.x = 0.5; l.v = 0.0; l.I = 0.0;
        auto rep = em::loop_step(l, 1e-4, [](double) { return 0.0; });
        ok = ok && rep.ok && std::abs(rep.residual) < 1e-10;
        d += " loop_residual=" + num(rep.residual) + " levels=L0,L1,L2 (no Maxwell L3)";
        add("T15", "EM L0-L2: Coulomb, pair energy, Lorentz force, loop RK4 identity; no L3 claim", ok, d);
    }

    // ---- T16: extended K6, 8000+ steps, variable dt, power failure, break, save/restore
    mp::Coupled k6;
    mp::Channels k6ch;
    std::vector<mp::ChannelRow> k6table;
    double k6_latent_expected = 0.0;
    {
        auto tab = mp::make_reaction_table();
        thermo::Params P; P.piston_drag = 0.0;
        thermo::State S = thermo::make_state(P, 0.020, 0.0, 293.15, P.x_min, 0.0);
        em::Circuit C; C.R = 20.0; C.L = 0.01;
        mp::Coupled cp; cp.init(P, S, C);
        cp.inventory = {{4, 1.0}, {2, 2.0}}; // CH4 + 2 O2
        const double dts[4] = {0.005, 0.01, 0.02, 0.05};
        const int N = 8200;
        bool ok = true; std::string why;
        int restores = 0;
        for (int i = 0; i < N; ++i) {
            const double dt = dts[i % 4];
            if (i == 3000) { cp.fail_power(); cp.break_circuit(); }
            // small reaction extent per step; limiting reagent enforced by mp::react
            mp::ReactResult rr;
            const double Vsrc = (i < 3000) ? 120.0 : 0.0;
            if (!cp.react_step(tab, 3, 1e-6, dt, Vsrc, 0.0, &rr, &why)) {
                // if O2/fuel exhausted, continue without reaction
                if (why == "extent_exceeds_limiting_reactant") {
                    if (!cp.step(dt, Vsrc, 0.0, 0.0, &why)) { ok = false; break; }
                } else { ok = false; break; }
            }
            if (i == 4000 || i == 6000) {
                const std::string snap = cp.snapshot();
                mp::Coupled cp2; std::string err;
                if (!cp2.restore(snap, err)) { ok = false; why = "restore:" + err; break; }
                const bool same = std::abs(cp2.th.T - cp.th.T) < 1e-12 && std::abs(cp2.th.x - cp.th.x) < 1e-12 &&
                                  std::abs(cp2.closed_energy() - cp.closed_energy()) < 1e-9 &&
                                  std::abs(cp2.ch.em_source_J - cp.ch.em_source_J) < 1e-9;
                if (!same) { ok = false; why = "restore_mismatch"; break; }
                cp = cp2; ++restores;
            }
            if (std::abs(cp.ledger_residual()) > 1e-7 * std::max(1.0, std::abs(cp.closed_energy()))) {
                ok = false; why = "ledger_residual"; break;
            }
        }
        k6 = cp; k6ch = cp.ch; k6table = mp::channel_table(cp.ch);
        k6_latent_expected = cp.th.m_v * P.L0;
        const double chem_expected = -8200.0 * 1e-6 * 802292.0;
        const bool ok2 = ok && cp.ch.steps >= 8000 && cp.ch.open_events == 1 &&
                         cp.ch.power_fail_events == 1 && cp.ch.reactions == 8200 &&
                         cp.ch.spark_J > 0.0 && std::abs(cp.ledger_residual()) < 1e-7 && restores == 2 &&
                         std::abs(cp.ch.chemical_J - chem_expected) < 1e-6;
        add("T16", "K6 extended: 8200 steps, variable dt, power failure, open circuit, 2 save/restore",
            ok2, "steps=" + std::to_string(cp.ch.steps) + " reactions=" + std::to_string(cp.ch.reactions) +
            " open=" + std::to_string(cp.ch.open_events) + " power_fail=" + std::to_string(cp.ch.power_fail_events) +
            " restores=" + std::to_string(restores) + " residual=" + num(cp.ledger_residual()) +
            " T=" + num(cp.th.T) + " x=" + num(cp.th.x) + (why.empty() ? "" : " why=" + why));
    }

    // ---- T17: snapshot checksum and corruption refusal
    {
        mp::Coupled cp = k6;
        const std::string snap = cp.snapshot();
        mp::Coupled cp2; std::string err;
        const bool ok1 = cp2.restore(snap, err) && std::abs(cp2.ledger_residual() - cp.ledger_residual()) < 1e-12 &&
                         cp2.ch.restores == cp.ch.restores + 1;
        std::string bad = snap;
        bad[bad.size() / 2] = (bad[bad.size() / 2] == '0') ? '1' : '0';
        mp::Coupled cp3; std::string err2;
        const bool ok2 = !cp3.restore(bad, err2) && (err2 == "checksum" || err2 == "trailing_data" || !err2.empty());
        std::string trail = snap + "x";
        mp::Coupled cp4; std::string err3;
        const bool ok3 = !cp4.restore(trail, err3);
        add("T17", "snapshot/restore exact; corrupted or trailing payload refused", ok1 && ok2 && ok3,
            "restore=" + std::string(ok1 ? "ok" : "fail") + " bad=" + err2 + " trailing=" + err3 +
            " bytes=" + std::to_string(snap.size()));
    }

    // ---- T18: NaN/Inf/zero/limits/overflow and atomic refusal
    {
        auto tab = mp::make_reaction_table();
        std::map<int, double> inv{{4, 1.0}, {2, 2.0}};
        mp::ReactionChannels ch;
        auto r_nan = mp::react(tab, *tab.find_reaction(3), inv, std::nan(""), ch);
        auto r_inf = mp::react(tab, *tab.find_reaction(3), inv, INFINITY, ch);
        auto r_zero = mp::react(tab, *tab.find_reaction(3), inv, 0.0, ch);
        const bool ok1 = !r_nan.ok && !r_inf.ok && !r_zero.ok && inv.size() == 2 && inv[4] == 1.0;
        thermo::Params P;
        thermo::State S = thermo::make_state(P, 0.02, 0.0, 300.0, 0.1, 0.0);
        em::Circuit C; C.R = 20.0;
        mp::Coupled cp; cp.init(P, S, C);
        const double e0 = cp.closed_energy();
        const bool ok2 = !cp.step(std::nan(""), 120.0, 0.0, 0.0) && !cp.step(0.01, INFINITY, 0.0, 0.0) &&
                         !cp.step(0.01, 120.0, -1.0, 0.0) && cp.closed_energy() == e0 && cp.ch.steps == 0;
        auto mats = mp::make_materials();
        std::string e;
        const double hneg = mp::phase_enthalpy(mats["Water"], 0.0, &e);
        const bool ok3 = hneg == 0.0 && e == "temperature_nonpositive";
        add("T18", "NaN/Inf/zero/negative/overflow inputs refused; state unchanged", ok1 && ok2 && ok3,
            "reaction_codes=" + r_nan.code + "," + r_inf.code + "," + r_zero.code + " phase=" + e);
    }

    // ---- T19: channel table
    {
        bool ok = k6table.size() >= 12;
        std::string d;
        int executed = 0;
        bool has_gravity_decomp = false;
        for (auto& r : k6table) {
            if (r.executed) ++executed;
            if (r.name == "phase_latent_delta" && r.kind.find("DECOMPOSITION") != std::string::npos) has_gravity_decomp = true;
            d += r.name + "=" + (r.executed ? "1" : "0") + " ";
        }
        const bool latent_ok = std::abs(k6ch.phase_latent_delta_J - k6_latent_expected) < 1e-6;
        ok = ok && executed >= 8 && has_gravity_decomp && latent_ok;
        add("T19", "channel table: executed channels listed, latent is a decomposition not a source",
            ok, "rows=" + std::to_string(k6table.size()) + " executed=" + std::to_string(executed) +
            " latent_delta=" + num(k6ch.phase_latent_delta_J) + " expected=" + num(k6_latent_expected) + " " + d);
    }

    // ---- T20: determinism
    {
        auto run = [&]() {
            auto tab = mp::make_reaction_table();
            thermo::Params P; P.piston_drag = 0.0;
            thermo::State S = thermo::make_state(P, 0.02, 0.0, 300.0, 0.1, 0.0);
            em::Circuit C; C.R = 20.0;
            mp::Coupled cp; cp.init(P, S, C); cp.inventory = {{4, 1.0}, {2, 2.0}};
            for (int i = 0; i < 200; ++i) {
                mp::ReactResult rr; std::string why;
                cp.react_step(tab, 3, 1e-6, 0.01, 120.0, 0.0, &rr, &why);
            }
            return cp.snapshot();
        };
        const std::string a = run(), b = run();
        add("T20", "determinism: same fixed sequence gives byte-identical snapshot", a == b,
            "bytes=" + std::to_string(a.size()));
    }

    // ---- write results JSON
    {
        std::ofstream o(out_path);
        o << "{\n \"stage\": \"03_MULTIPHYSICS\",\n \"tests\": [\n";
        for (size_t i = 0; i < g_tests.size(); ++i) {
            o << "  {\"id\": \"" << esc(g_tests[i].id) << "\", \"name\": \"" << esc(g_tests[i].name)
              << "\", \"verdict\": \"" << g_tests[i].verdict << "\", \"detail\": \"" << esc(g_tests[i].detail) << "\"}"
              << (i + 1 < g_tests.size() ? "," : "") << "\n";
        }
        o << " ],\n \"pass\": " << (int)g_tests.size() - g_fail << ",\n \"fail\": " << g_fail << "\n}\n";
    }

    // ---- oracle inputs (independent Python oracle compares these)
    if (!oracle_path.empty()) {
        auto tab = mp::make_reaction_table();
        std::ofstream o(oracle_path);
        o << "{\n";
        const K1Res k1 = run_k1();
        const K1bRes k1b = run_k1b();
        const K2Res k2 = run_k2();
        o << " \"k1\": {\"T_end\": " << num(k1.T_end) << ", \"W_ext\": " << num(k1.W_ext)
          << ", \"E_stop\": " << num(k1.E_stop) << ", \"balance\": " << num(k1.balance)
          << ", \"closure\": " << num(k1.closure) << ", \"p_end\": " << num(k1.p_end) << "},\n";
        o << " \"k1b\": {\"T_end\": " << num(k1b.T_end) << ", \"Q_out\": " << num(k1b.Qout)
          << ", \"W_ext\": " << num(k1b.W_ext) << ", \"E_stop\": " << num(k1b.E_stop)
          << ", \"balance\": " << num(k1b.balance) << "},\n";
        o << " \"k2\": {\"balance\": " << num(k2.balance) << ", \"mass_defect\": " << num(k2.mass_defect)
          << ", \"charge\": " << num(k2.charge_tot) << ", \"mass\": " << num(k2.mass_tot) << "},\n";
        // reaction cases
        auto rcase = [&](int rid, std::map<int, double> inv, double x, const char* key, bool comma) {
            mp::ReactionChannels ch;
            auto r = mp::react(tab, *tab.find_reaction(rid), inv, x, ch);
            o << " \"" << key << "\": {\"ok\": " << (r.ok ? "true" : "false")
              << ", \"extent\": " << num(r.extent_mol) << ", \"energy_J\": " << num(r.energy_J)
              << ", \"mass_before\": " << num(r.mass_before_kg) << ", \"mass_after\": " << num(r.mass_after_kg)
              << ", \"O_before\": " << num(r.oxygen_atoms_before) << ", \"O_after\": " << num(r.oxygen_atoms_after)
              << ", \"element_res\": " << num(r.element_balance_residual)
              << ", \"limiting\": " << r.limiting_species << "}" << (comma ? "," : "") << "\n";
        };
        rcase(1, {{1, 4.0}, {2, 3.0}}, 1.0, "r_fe", true);
        rcase(2, {{9, 2.0}, {2, 1.0}}, 1.0, "r_cu", true);
        rcase(3, {{4, 1.0}, {2, 2.0}}, 1.0, "r_ch4", true);
        rcase(4, {{11, 1.0}, {2, 1.0}}, 1.0, "r_coal", true);
        rcase(5, {{8, 1.0}}, 1.0, "r_melt", true);
        rcase(6, {{7, 1.0}}, 1.0, "r_vap", true);
        rcase(7, {{7, 1.0}}, 1.0, "r_elec", true);
        rcase(3, {{4, 1.0}, {2, 1.5}}, 0.75, "r_ch4_limited", true);
        auto mats = mp::make_materials();
        auto h = [&](const char* id, double T) { return mp::phase_enthalpy(mats[id], T); };
        o << " \"phase\": {";
        o << "\"water_h_250\": " << num(h("Water", 250.0))
          << ", \"water_h_300\": " << num(h("Water", 300.0))
          << ", \"water_h_melt\": " << num(h("Water", 273.0))
          << ", \"water_h_melt_plus\": " << num(h("Water", 273.0) + 0.5 * mats["Water"].L_fusion)
          << ", \"water_T_300\": " << num(mp::phase_temperature(mats["Water"], h("Water", 300.0)))
          << ", \"iron_h_1811\": " << num(h("StarIron", 1811.0))
          << ", \"iron_L\": " << num(mats["StarIron"].L_fusion) << "},\n";
        // stiff RK4
        em::LoopInDipole l; l.L = 1e-4; l.R = 0.1; l.mp = 0.1; l.x = 0.5; l.v = 0.0; l.I = 1.0;
        auto rep = em::loop_step(l, 0.01, [](double) { return 0.0; });
        o << " \"stiff\": {\"I_after\": " << num(l.I) << ", \"exact\": " << num(std::exp(-10.0))
          << ", \"residual\": " << num(rep.residual) << "},\n";
        // coupled K6 summary
        o << " \"k6\": {\"steps\": " << k6ch.steps << ", \"residual\": " << num(k6.ledger_residual())
          << ", \"T\": " << num(k6.th.T) << ", \"x\": " << num(k6.th.x)
          << ", \"em_source\": " << num(k6ch.em_source_J) << ", \"em_joule\": " << num(k6ch.em_joule_J)
          << ", \"chemical\": " << num(k6ch.chemical_J) << ", \"heat_in\": " << num(k6ch.heat_in_J)
          << ", \"heat_out\": " << num(k6ch.heat_out_J) << ", \"heat_rejected_hi\": " << num(k6ch.heat_rejected_hi_J)
          << ", \"spark\": " << num(k6ch.spark_J) << ", \"work_ext_atm\": " << num(k6ch.work_ext_atm_J)
          << ", \"gravity\": " << num(k6ch.gravity_J) << ", \"phase_latent_delta\": " << num(k6ch.phase_latent_delta_J)
          << ", \"open_events\": " << k6ch.open_events << ", \"power_fail_events\": " << k6ch.power_fail_events
          << ", \"restores\": " << k6ch.restores << "}\n";
        o << "}\n";
    }

    // ---- channel table JSON
    if (!channels_path.empty()) {
        std::ofstream o(channels_path);
        o << "{\n \"stage\": \"03_MULTIPHYSICS\",\n \"run\": \"K6 extended 8200 steps (variable dt, power failure, open circuit, 2 restores)\",\n";
        o << " \"steps\": " << k6ch.steps << ",\n \"channels\": [\n";
        for (size_t i = 0; i < k6table.size(); ++i) {
            const auto& r = k6table[i];
            o << "  {\"name\": \"" << esc(r.name) << "\", \"unit\": \"" << r.unit << "\", \"kind\": \""
              << esc(r.kind) << "\", \"executed\": " << (r.executed ? "true" : "false")
              << ", \"value\": " << num(r.value) << ", \"events\": " << r.events << "}"
              << (i + 1 < k6table.size() ? "," : "") << "\n";
        }
        o << " ]\n}\n";
    }

    std::printf("TOTAL %d: PASS %d FAIL %d\n", (int)g_tests.size(), (int)g_tests.size() - g_fail, g_fail);
    return g_fail == 0 ? 0 : 1;
}
