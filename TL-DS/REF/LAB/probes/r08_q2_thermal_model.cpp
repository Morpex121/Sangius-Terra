// POST-OPUS HAIKU · PROBES/r08_q2_thermal_model.cpp
// Q2 bounded thermal model (explicit opt-in, caller-supplied c and T_ref):
//   U = m * c * (T - T_ref),  T = T_ref + U / (m * c)
// RED on base: no model exists, temperature_K never follows U under exchange.
// GREEN on candidate: T follows U when the model is supplied; default behaviour
// (no model) leaves T as a carried label -> snapshots/digest unchanged.
#include "uct.hpp"
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>
using namespace uct;
static State body(double m, double U, double T, double V, Vec3 com, uint64_t sid) {
    State s; s.mass_kg = m; s.internal_energy_J = U; s.temperature_K = T; s.volume_m3 = V; s.com_m = com;
    s.state_id = sid;
    s.inertia_kgm2.m[0][0] = s.inertia_kgm2.m[1][1] = s.inertia_kgm2.m[2][2] = 1.0;
    return s;
}
int main() {
    int fail = 0, total = 0;
    auto rec = [&](const char* id, const char* what, bool ok, const std::string& detail) {
        ++total; if (!ok) ++fail;
        std::printf("[%s] %s %s — %s\n", ok ? "PASS" : "FAIL", id, what, detail.c_str());
    };
#ifdef UCT_THERMAL_MODEL
    const ThermalModel tm{1000.0, 0.0};   // caller-supplied: c = 1000 J/(kg K), T_ref = 0 K
    // (1) exchange: U x51 -> T follows U when the model is applied explicitly
    {
        State s = body(1.0, 1000.0, 1.0, 2e-3, {0, 0, 0}, 0);
        Ledger L; Exchange ex; ex.kind = ExchangeKind::Source; ex.internal_energy_J = 50000.0;
        std::string code;
        const bool ok_ex = apply_exchange(s, ex, L, code);
        std::string terr;
        const bool ok_t = apply_temperature_from_energy(s, tm, &terr);
        const double want = tm.reference_T_K + s.internal_energy_J / (s.mass_kg * tm.specific_heat_JkgK);
        rec("R08a", "exchange: T follows U under the explicit bounded model (T = T_ref + U/(m c))",
            ok_ex && ok_t && s.temperature_K == want && std::abs(s.temperature_K - 51.0) < 1e-12,
            "U=" + std::to_string(s.internal_energy_J) + " T=" + std::to_string(s.temperature_K) +
                " want=" + std::to_string(want) + " err=" + terr);
    }
    // (2) round trip: energy_from_temperature then temperature_from_energy
    {
        double U = 0.0, T = 0.0; std::string e1, e2;
        const bool ok1 = energy_from_temperature(tm, 2.0, 300.0, U, &e1);
        const bool ok2 = temperature_from_energy(tm, 2.0, U, T, &e2);
        rec("R08b", "bounded model is invertible: T -> U -> T (exact within 1e-12 relative)",
            ok1 && ok2 && std::abs(T - 300.0) <= 1e-12 * 300.0,
            "U=" + std::to_string(U) + " T=" + std::to_string(T));
    }
    // (3) split: children's T equals the T derived from their own U (linear model, U0=0)
    {
        State parent = body(1.0, 300000.0, 300.0, 2e-3, {0, 0, 0}, 7);
        std::vector<ChildSpec> cs(2);
        for (int i = 0; i < 2; ++i) {
            cs[i].weight = 0.5; cs[i].com_m = {i ? 0.5 : -0.5, 0, 0};
            cs[i].inertia_kgm2.m[0][0] = cs[i].inertia_kgm2.m[1][1] = cs[i].inertia_kgm2.m[2][2] = 1.0;
            cs[i].volume_m3 = 1e-3;
        }
        auto sr = split(parent, cs, Policy::AllowEnergyChannel, 1e-9);
        bool ok = sr.ok && sr.children.size() == 2;
        for (const auto& c : sr.children) ok = ok && thermal_consistent(c, tm, 1e-9);
        rec("R08c", "split: every child is thermally consistent with its own U (same material, no phase)",
            ok, "children=" + std::to_string(sr.children.size()) + " code=" + sr.code);
    }
    // (4) merge with thermal model: merged T derived from merged U; permutation-invariant
    {
        std::vector<State> p = {body(1.0, 300000.0, 300.0, 1e-3, {0, 0, 0}, 11),
                                body(2.0, 620000.0, 310.0, 2e-3, {1, 0, 0}, 22),
                                body(3.0, 960000.0, 320.0, 3e-3, {2, 1, 0}, 33)};
        auto r1 = merge(p, Policy::AllowEnergyChannel | Policy::AllowCenterRelax, 1e-9, &tm);
        std::vector<State> q = {p[2], p[0], p[1]};
        auto r2 = merge(q, Policy::AllowEnergyChannel | Policy::AllowCenterRelax, 1e-9, &tm);
        const bool ok = r1.ok && r2.ok && r1.temperature_derived && r2.temperature_derived &&
                        thermal_consistent(r1.merged, tm, 1e-12) &&
                        r1.merged.temperature_K == r2.merged.temperature_K &&
                        r1.merged.internal_energy_J == r2.merged.internal_energy_J &&
                        hash_state(r1.merged) == hash_state(r2.merged);
        rec("R08d", "merge(thermal): T derived from merged U, permutation-invariant",
            ok, "T=" + std::to_string(r1.merged.temperature_K) + " derived=" +
                std::to_string((int)r1.temperature_derived) + " hash_eq=" +
                std::to_string((int)(hash_state(r1.merged) == hash_state(r2.merged))));
    }
    // (5) default (no model): T stays the carried label; behaviour unchanged
    {
        State a = body(1.0, 500.0, 250.0, 1e-3, {0, 0, 0}, 5);
        State b = body(1.0, 500.0, 350.0, 1e-3, {0, 0, 0}, 6);
        auto m1 = merge({a, b}, Policy::AllowEnergyChannel, 1e-9);
        rec("R08e", "merge without a model: T is the carried label, temperature_derived=false",
            m1.ok && !m1.temperature_derived && m1.merged.temperature_K == 250.0,
            "T=" + std::to_string(m1.merged.temperature_K) + " derived=" +
                std::to_string((int)m1.temperature_derived));
    }
    // (6) inadmissible model / input refused atomically
    {
        ThermalModel bad{0.0, 0.0};
        State s = body(1.0, 1000.0, 300.0, 1e-3, {0, 0, 0}, 0);
        std::string err; const double T_before = s.temperature_K;
        const bool refused = !apply_temperature_from_energy(s, bad, &err) && err == "invalid_thermal_model" &&
                             s.temperature_K == T_before;
        rec("R08f", "invalid ThermalModel (c<=0) refused atomically, state untouched", refused,
            "err=" + err + " T=" + std::to_string(s.temperature_K));
    }
    // (7) exchange without model: T remains a label (documented, not authoritative)
    {
        State s = body(1.0, 1000.0, 300.0, 2e-3, {0, 0, 0}, 0);
        Ledger L; Exchange ex; ex.kind = ExchangeKind::Source; ex.internal_energy_J = 50000.0;
        std::string code;
        const bool ok_ex = apply_exchange(s, ex, L, code);
        rec("R08g", "exchange without model: T unchanged (label), U changed, state valid",
            ok_ex && s.internal_energy_J == 51000.0 && s.temperature_K == 300.0 && validate(s).empty(),
            "U=" + std::to_string(s.internal_energy_J) + " T=" + std::to_string(s.temperature_K));
    }
#else
    // BASE: the bounded model does not exist and T never follows U.
    {
        State s = body(1.0, 1000.0, 300.0, 2e-3, {0, 0, 0}, 0);
        Ledger L; Exchange ex; ex.kind = ExchangeKind::Source; ex.internal_energy_J = 50000.0;
        std::string code;
        const bool ok_ex = apply_exchange(s, ex, L, code);
        rec("R08a", "exchange: T follows U (RED on base: no thermal model, T stays 300)",
            ok_ex && s.temperature_K != 300.0,
            "U=" + std::to_string(s.internal_energy_J) + " T=" + std::to_string(s.temperature_K));
    }
#endif
    std::printf("TOTAL %d: PASS %d FAIL %d\n", total, total - fail, fail);
    return fail ? 1 : 0;
}
