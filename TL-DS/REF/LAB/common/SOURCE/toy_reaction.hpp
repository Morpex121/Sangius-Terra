// GRAND-CONVERGENCE-HAIKU-1 · SOURCE/toy_reaction.hpp
//
// H07 / K6 — PARAMETERISED TOY REACTION, MODEL_ONLY.
//
// There is no canonical reaction-thermochemistry table in the mirror, so this
// header does NOT claim any material data: species, stoichiometry, molar masses
// and dH are supplied by the caller.  What is checked is the STRUCTURE:
//   * element balance and charge balance of the reaction are validated;
//   * extent is limited by the limiting reactant (oxygen-limited case included);
//   * mass is conserved by molar mass x extent;
//   * the enthalpy change is booked to explicit channels (chemical / heat), not U.
//
// Evidence level: MODEL_ONLY.  Not production data.  Not in UE.
#pragma once

#include <cmath>
#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace toy {

struct SpeciesDef {
    int id = 0;
    std::string name;
    double molar_mass_kg_per_mol = 0.0;
    double charge_per_mol = 0.0;
    std::vector<std::pair<int, double>> elements;   // element id -> atoms per molecule
};

using SpeciesTable = std::map<int, SpeciesDef>;
using Composition = std::map<int, double>;          // species id -> mol

struct ReactionDef {
    std::vector<std::pair<int, double>> lhs;        // species id, stoichiometric coefficient
    std::vector<std::pair<int, double>> rhs;
    double dH_J_per_mol = 0.0;                      // < 0 = exothermic
};

struct Check {
    bool ok = false;
    std::string why;
};

inline Check validate_reaction(const ReactionDef& r, const SpeciesTable& t) {
    if (r.lhs.empty() || r.rhs.empty()) return {false, "empty_side"};
    if (!std::isfinite(r.dH_J_per_mol)) return {false, "nonfinite_dH"};
    std::map<int, double> el, er;
    double ql = 0.0, qr = 0.0, ml = 0.0, mr = 0.0;
    for (const auto& [sid, c] : r.lhs) {
        auto it = t.find(sid);
        if (it == t.end()) return {false, "unknown_species"};
        if (!(c > 0.0) || !std::isfinite(c)) return {false, "bad_coefficient"};
        for (const auto& [e, n] : it->second.elements) el[e] += n * c;
        ql += it->second.charge_per_mol * c;
        ml += it->second.molar_mass_kg_per_mol * c;
    }
    for (const auto& [sid, c] : r.rhs) {
        auto it = t.find(sid);
        if (it == t.end()) return {false, "unknown_species"};
        if (!(c > 0.0) || !std::isfinite(c)) return {false, "bad_coefficient"};
        for (const auto& [e, n] : it->second.elements) er[e] += n * c;
        qr += it->second.charge_per_mol * c;
        mr += it->second.molar_mass_kg_per_mol * c;
    }
    if (el.size() != er.size()) return {false, "element_balance"};
    for (const auto& [e, n] : el) {
        auto it = er.find(e);
        if (it == er.end() || std::abs(it->second - n) > 1e-12 * std::max(1.0, n)) return {false, "element_balance"};
    }
    if (std::abs(ql - qr) > 1e-12) return {false, "charge_balance"};
    if (std::abs(ml - mr) > 1e-12 * std::max(1.0, ml)) return {false, "mass_balance"};
    return {true, "ok"};
}

// largest extent allowed by the inventory on the left-hand side
inline double max_extent(const ReactionDef& r, const Composition& n) {
    double best = 0.0;
    bool first = true;
    for (const auto& [sid, c] : r.lhs) {
        auto it = n.find(sid);
        const double have = it == n.end() ? 0.0 : it->second;
        const double x = have / c;
        if (first || x < best) { best = x; first = false; }
    }
    return first ? 0.0 : best;
}

struct Channels {
    double chemical_J = 0.0;   // stored chemical energy change (negative for exothermic)
    double heat_in_J = 0.0;    // heat delivered to the holder
};

struct Result {
    bool ok = false;
    std::string code;
    double extent_mol = 0.0;
    double energy_J = 0.0;      // -dH * extent (>0 for exothermic)
    double mass_before_kg = 0.0, mass_after_kg = 0.0;
};

// extent-limited reaction; atomic: the inventory changes only on success
inline Result react(const ReactionDef& r, const SpeciesTable& t, Composition& n, double requested_mol,
                    Channels& ch) {
    Result out;
    const Check v = validate_reaction(r, t);
    if (!v.ok) { out.code = "reaction_invalid:" + v.why; return out; }
    if (!(requested_mol > 0.0) || !std::isfinite(requested_mol)) { out.code = "bad_extent"; return out; }
    const double xmax = max_extent(r, n);
    if (requested_mol > xmax * (1.0 + 1e-12)) { out.code = "extent_exceeds_limiting_reactant"; return out; }
    const double x = std::min(requested_mol, xmax);
    Composition m = n;
    double mass_before = 0.0, mass_after = 0.0;
    for (const auto& [sid, c] : r.lhs) {
        auto it = m.find(sid);
        it->second -= c * x;
        if (it->second < 0.0 && it->second > -1e-12) it->second = 0.0;
        if (it->second < 0.0) { out.code = "negative_inventory"; return out; }
    }
    for (const auto& [sid, c] : r.rhs) m[sid] += c * x;
    for (const auto& [sid, mol] : m) mass_after += t.at(sid).molar_mass_kg_per_mol * mol;
    for (const auto& [sid, mol] : n) mass_before += t.at(sid).molar_mass_kg_per_mol * mol;
    const double released = -r.dH_J_per_mol * x;
    Channels c2 = ch;
    c2.chemical_J += r.dH_J_per_mol * x;
    c2.heat_in_J += released;
    n.swap(m);
    ch = c2;
    out.ok = true;
    out.code = "ok";
    out.extent_mol = x;
    out.energy_J = released;
    out.mass_before_kg = mass_before;
    out.mass_after_kg = mass_after;
    return out;
}

}  // namespace toy
