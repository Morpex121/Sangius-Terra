// GRAND-CONVERGENCE-HAIKU-1 · SOURCE/multiphysics.hpp · 03_MULTIPHYSICS
//
// Header-only CPU reference for stage 03.  It uses the REAL project headers:
//   uct.hpp (state / conservation), em_core.hpp (L0 circuit, L1 fields, L2 Lorentz/loop),
//   thermo_cycle.hpp (closed water/steam/piston loop).
//
// What this file adds:
//   * a conservative reaction table with explicit stoichiometry, dH, limiting
//     reactant, parameter source and a SYNTHETIC / CATALOG_PROXY marker;
//   * a catalog-backed phase model (melting/freezing, latent heat) using the exact
//     values of project/External/SPF/Data/Materials/materials.csv rows;
//   * a coupled ledger that books Joule heat, mechanical work, gravitational
//     potential energy, chemical energy and phase latent heat EXACTLY ONCE;
//   * snapshot/restore of the coupled state (checksummed).
//
// Evidence level: PASS_STANDALONE / PASS_STATIC_ANALYSIS (CPU).  No UE, no GPU.
// EM levels are L0-L2 only; there is NO Maxwell L3 solver.
#pragma once

#include "uct.hpp"
#include "em_core.hpp"
#include "thermo_cycle.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace mp {

constexpr double R_GAS = 8.314462618;        // J/(mol K), CODATA / PhysicalUnits.h
constexpr double G_STD = 9.80665;            // m/s^2, standard gravity
constexpr double CATALOG_SHA256_FIRST16 = 0; // filled in docs/results, not used as a number

// ------------------------------------------------------------------ helpers
inline double rel(double a, double b) {
    const double s = std::max({std::abs(a), std::abs(b), 1e-300});
    return std::abs(a - b) / s;
}

inline bool finite(double x) { return std::isfinite(x); }

inline std::string hx(double x) {
    uint64_t b = 0;
    std::memcpy(&b, &x, sizeof b);
    char buf[32];
    std::snprintf(buf, sizeof buf, "%016llx", (unsigned long long)b);
    return buf;
}
inline bool unhx(const std::string& t, double& x) {
    if (t.size() != 16) return false;
    char* end = nullptr;
    const unsigned long long b = std::strtoull(t.c_str(), &end, 16);
    if (!end || *end != '\0') return false;
    uint64_t u = (uint64_t)b;
    std::memcpy(&x, &u, sizeof x);
    return true;
}
inline uint64_t fnv1a(const std::string& s) {
    uint64_t h = 1469598103934665603ULL;
    for (unsigned char c : s) { h ^= c; h *= 1099511628211ULL; }
    return h;
}

// ------------------------------------------------------------------ species / reactions
struct SpeciesDef {
    int id = 0;
    std::string name, formula, source;
    double molar_mass_kg_per_mol = 0.0;
    std::vector<std::pair<int, double>> elements;   // element id -> atoms per molecule
    double charge_per_mol = 0.0;
    bool synthetic = false;
};

struct ReactionDef {
    int id = 0;
    std::string name, source, kind;   // kind: CATALOG_PROXY / STANDARD_THERMOCHEMISTRY / SYNTHETIC / CATALOG_PHASE
    bool synthetic = false;
    std::vector<std::pair<int, double>> lhs, rhs;
    double dH_J_per_mol = 0.0;        // reaction as written; < 0 exothermic
    std::string limiting_note;
};

struct ReactionTable {
    std::map<int, SpeciesDef> species;
    std::map<int, ReactionDef> reactions;

    const SpeciesDef* find_species(int id) const {
        auto it = species.find(id);
        return it == species.end() ? nullptr : &it->second;
    }
    const ReactionDef* find_reaction(int id) const {
        auto it = reactions.find(id);
        return it == reactions.end() ? nullptr : &it->second;
    }
};

// Elements: 1 H, 6 C, 8 O, 26 Fe, 29 Cu.  Atomic masses are the standard
// CIAAW/CODATA values (g/mol), converted to kg/mol.  No catalog value is edited.
inline constexpr double kAtomicMassKgPerMol(int z) {
    switch (z) {
        case 1:  return 0.001008;
        case 6:  return 0.012011;
        case 8:  return 0.015999;
        case 26: return 0.055845;
        case 29: return 0.063546;
        default: return 0.0;
    }
}

inline ReactionTable make_reaction_table() {
    ReactionTable t;
    auto add = [&](int id, const char* name, const char* formula, std::vector<std::pair<int, double>> el,
                   bool synthetic, const char* src) {
        SpeciesDef s;
        s.id = id; s.name = name; s.formula = formula; s.elements = std::move(el);
        s.synthetic = synthetic; s.source = src;
        double m = 0.0;
        for (auto& [z, n] : s.elements) m += kAtomicMassKgPerMol(z) * n;
        s.molar_mass_kg_per_mol = m;
        t.species[id] = s;
    };
    // Species present in the project catalog or standard thermochemistry.
    add(1, "StarIron (catalog id StarIron; Fe)", "Fe", {{26, 1}}, false,
        "materials.csv row StarIron (density 7800, t_melt 1811 K, cp_solid 830 J/kgK, latent_fusion 356000 J/kg); Fe molar mass 55.845 g/mol");
    add(2, "O2", "O2", {{8, 2}}, false, "standard molar mass 31.998 g/mol; element O");
    add(3, "Fe2O3", "Fe2O3", {{26, 2}, {8, 3}}, false, "standard molar mass 159.687 g/mol");
    add(4, "CH4", "CH4", {{6, 1}, {1, 4}}, true, "SYNTHETIC fuel species (not a catalog material); standard molar mass 16.043 g/mol");
    add(5, "CO2", "CO2", {{6, 1}, {8, 2}}, false, "standard molar mass 44.009 g/mol");
    add(6, "H2O(g)", "H2O", {{1, 2}, {8, 1}}, false, "standard molar mass 18.015 g/mol");
    add(7, "Water (catalog id Water; H2O liquid)", "H2O", {{1, 2}, {8, 1}}, false,
        "materials.csv row Water (t_melt 273 K, t_boil 373 K, cp_solid 2217, cp_liquid 4217, cp_gas 2067, latent_fusion 350016 J/kg, latent_vaporization 2350080 J/kg)");
    add(8, "Ice (catalog id Ice; H2O solid)", "H2O", {{1, 2}, {8, 1}}, false,
        "materials.csv row Ice (t_melt 273.15 K, cp_solid 2230, latent_fusion 351552 J/kg)");
    add(9, "NativeCopper (catalog id NativeCopper; Cu)", "Cu", {{29, 1}}, false,
        "materials.csv row NativeCopper (density 8960, t_melt 1500 K, elec 100, flags oxidizes, cp_solid 752, latent_fusion 307425)");
    add(10, "CuO", "CuO", {{29, 1}, {8, 1}}, false, "standard molar mass 79.545 g/mol");
    add(11, "Coal (catalog id Coal; carbon-surrogate C)", "C", {{6, 1}}, true,
        "materials.csv row Coal (density 1350, t_melt 1500 K, cp_solid 810, latent_fusion 410190); C is a SYNTHETIC surrogate, coal is not pure carbon");
    add(12, "H2", "H2", {{1, 2}}, false, "standard molar mass 2.016 g/mol");

    auto rea = [&](int id, const char* name, std::vector<std::pair<int, double>> lhs,
                   std::vector<std::pair<int, double>> rhs, double dH, bool synthetic,
                   const char* kind, const char* src, const char* lim) {
        ReactionDef r;
        r.id = id; r.name = name; r.lhs = std::move(lhs); r.rhs = std::move(rhs);
        r.dH_J_per_mol = dH; r.synthetic = synthetic; r.kind = kind; r.source = src;
        r.limiting_note = lim;
        t.reactions[id] = r;
    };
    // Standard enthalpies of formation (298.15 K, NIST-JANAF / CRC Handbook):
    //   Fe2O3(s) -824.2 kJ/mol, CuO(s) -157.3 kJ/mol, CO2(g) -393.51 kJ/mol,
    //   H2O(g) -241.826 kJ/mol, CH4(g) -74.87 kJ/mol.
    // Reaction dH = sum(nu * dHf), as written; negative = exothermic.
    rea(1, "iron oxidation 4Fe + 3O2 -> 2Fe2O3", {{1, 4}, {2, 3}}, {{3, 2}}, -1648400.0, false,
        "CATALOG_PROXY_PLUS_STANDARD_THERMOCHEMISTRY",
        "NIST-JANAF/CRC dHf Fe2O3(s) = -824.2 kJ/mol; 2 * -824.2 = -1648.4 kJ/mol reaction; material mapping StarIron -> Fe",
        "O2 or Fe, whichever is exhausted first; extent = min(nFe/4, nO2/3)");
    rea(2, "copper oxidation 2Cu + O2 -> 2CuO", {{9, 2}, {2, 1}}, {{10, 2}}, -314600.0, false,
        "CATALOG_PROXY_PLUS_STANDARD_THERMOCHEMISTRY",
        "NIST-JANAF/CRC dHf CuO(s) = -157.3 kJ/mol; 2 * -157.3 = -314.6 kJ/mol reaction; catalog NativeCopper elec=100, flags oxidizes",
        "O2 or Cu, whichever is exhausted first; extent = min(nCu/2, nO2/1)");
    rea(3, "methane combustion CH4 + 2O2 -> CO2 + 2H2O(g)", {{4, 1}, {2, 2}}, {{5, 1}, {6, 2}},
        -802292.0, true, "SYNTHETIC_FUEL_STANDARD_THERMOCHEMISTRY",
        "NIST-JANAF/CRC dHf CO2 -393.51, H2O(g) -241.826, CH4 -74.87 kJ/mol -> dH = -802.292 kJ/mol (LHV, H2O gas); CH4 is SYNTHETIC (not in catalog)",
        "O2 or CH4, whichever is exhausted first; extent = min(nCH4/1, nO2/2)");
    rea(4, "coal-surrogate combustion C + O2 -> CO2", {{11, 1}, {2, 1}}, {{5, 1}}, -393510.0, true,
        "SYNTHETIC_MAPPING_PLUS_STANDARD_THERMOCHEMISTRY",
        "NIST-JANAF/CRC dHf CO2 -393.51 kJ/mol; Coal -> C is a SYNTHETIC surrogate (coal is not pure carbon)",
        "O2 or C, whichever is exhausted first; extent = min(nC/1, nO2/1)");
    rea(5, "water melting H2O(s) -> H2O(l)", {{8, 1}}, {{7, 1}}, 6305.5, false, "CATALOG_PHASE",
        "materials.csv row Water latent_fusion 350016 J/kg * 0.018015 kg/mol = 6305.5 J/mol; t_melt 273 K",
        "H2O(s) inventory; extent = n_ice");
    rea(6, "water vaporisation H2O(l) -> H2O(g)", {{7, 1}}, {{6, 1}}, 42339.0, false, "CATALOG_PHASE",
        "materials.csv row Water latent_vaporization 2350080 J/kg * 0.018015 kg/mol = 42339 J/mol; t_boil 373 K",
        "H2O(l) inventory; extent = n_liquid");
    rea(7, "water electrolysis H2O(l) -> H2 + 0.5O2", {{7, 1}}, {{12, 1}, {2, 0.5}}, 285830.0, false,
        "STANDARD_THERMOCHEMISTRY_SYNTHETIC_SCOPE",
        "NIST-JANAF dHf H2O(l) -285.83 kJ/mol; reverse reaction +285.83 kJ/mol; only used as an endothermic control",
        "H2O(l) inventory; extent = n_liquid");
    return t;
}

struct ReactionChannels {
    double chemical_J = 0.0;      // signed stored chemical energy change (negative = released)
    double heat_released_J = 0.0; // positive for exothermic, delivered to the thermal owner
};

struct ReactResult {
    bool ok = false;
    std::string code;
    int limiting_species = 0;
    double limiting_extent_mol = 0.0;
    double extent_mol = 0.0;
    double energy_J = 0.0;             // -dH * extent (>0 exothermic)
    double mass_before_kg = 0.0, mass_after_kg = 0.0;
    double element_balance_residual = 0.0;
    double charge_balance_residual = 0.0;
    double oxygen_atoms_before = 0.0, oxygen_atoms_after = 0.0;
};

inline double species_mass_kg(const ReactionTable& t, const std::map<int, double>& n) {
    double m = 0.0;
    for (auto& [sid, mol] : n) {
        auto* s = t.find_species(sid);
        if (s) m += s->molar_mass_kg_per_mol * mol;
    }
    return m;
}

inline double oxygen_atoms(const ReactionTable& t, const std::map<int, double>& n) {
    double o = 0.0;
    for (auto& [sid, mol] : n) {
        auto* s = t.find_species(sid);
        if (!s) continue;
        for (auto& [z, cnt] : s->elements) if (z == 8) o += cnt * mol;
    }
    return o;
}

// Validate element, charge and mass balance of a reaction.
inline bool validate_reaction(const ReactionTable& t, const ReactionDef& r, std::string& why) {
    if (r.lhs.empty() || r.rhs.empty()) { why = "empty_side"; return false; }
    if (!finite(r.dH_J_per_mol)) { why = "nonfinite_dH"; return false; }
    std::map<int, double> el, er;
    double ql = 0.0, qr = 0.0, ml = 0.0, mr = 0.0;
    for (auto& [sid, c] : r.lhs) {
        auto* s = t.find_species(sid);
        if (!s) { why = "unknown_species"; return false; }
        if (!(c > 0.0) || !finite(c)) { why = "bad_coefficient"; return false; }
        for (auto& [z, n] : s->elements) el[z] += n * c;
        ql += s->charge_per_mol * c; ml += s->molar_mass_kg_per_mol * c;
    }
    for (auto& [sid, c] : r.rhs) {
        auto* s = t.find_species(sid);
        if (!s) { why = "unknown_species"; return false; }
        if (!(c > 0.0) || !finite(c)) { why = "bad_coefficient"; return false; }
        for (auto& [z, n] : s->elements) er[z] += n * c;
        qr += s->charge_per_mol * c; mr += s->molar_mass_kg_per_mol * c;
    }
    if (el.size() != er.size()) { why = "element_balance"; return false; }
    for (auto& [z, n] : el) {
        auto it = er.find(z);
        if (it == er.end() || std::abs(it->second - n) > 1e-12 * std::max(1.0, n)) {
            why = "element_balance"; return false;
        }
    }
    if (std::abs(ql - qr) > 1e-12) { why = "charge_balance"; return false; }
    if (std::abs(ml - mr) > 1e-12 * std::max(1.0, ml)) { why = "mass_balance"; return false; }
    why = "ok";
    return true;
}

// Limiting reactant and its extent; the table is explicit, no hidden default.
inline double max_extent(const ReactionTable& t, const ReactionDef& r,
                         const std::map<int, double>& n, int* limiting_species = nullptr) {
    double best = 0.0;
    int best_sid = 0;
    bool first = true;
    for (auto& [sid, c] : r.lhs) {
        auto it = n.find(sid);
        const double have = (it == n.end()) ? 0.0 : it->second;
        if (have < 0.0 || !finite(have)) { if (limiting_species) *limiting_species = 0; return 0.0; }
        const double x = have / c;
        if (first || x < best) { best = x; best_sid = sid; first = false; }
    }
    if (limiting_species) *limiting_species = best_sid;
    return first ? 0.0 : best;
}

// Extent-limited conservative reaction.  Atomic: inventory changes only on success.
inline ReactResult react(const ReactionTable& t, const ReactionDef& r,
                         std::map<int, double>& n, double requested_mol,
                         ReactionChannels& ch) {
    ReactResult out;
    std::string why;
    if (!validate_reaction(t, r, why)) { out.code = "reaction_invalid:" + why; return out; }
    if (!(requested_mol > 0.0) || !finite(requested_mol)) { out.code = "bad_extent"; return out; }
    int lim = 0;
    const double xmax = max_extent(t, r, n, &lim);
    out.limiting_species = lim;
    out.limiting_extent_mol = xmax;
    if (requested_mol > xmax * (1.0 + 1e-12)) { out.code = "extent_exceeds_limiting_reactant"; return out; }
    const double x = std::min(requested_mol, xmax);
    std::map<int, double> m = n;
    for (auto& [sid, c] : r.lhs) {
        auto it = m.find(sid);
        if (it == m.end()) { out.code = "missing_reactant"; return out; }
        it->second -= c * x;
        if (it->second < 0.0 && it->second > -1e-12) it->second = 0.0;
        if (it->second < 0.0) { out.code = "negative_inventory"; return out; }
    }
    for (auto& [sid, c] : r.rhs) {
        m[sid] += c * x;
    }
    // independent element / charge / oxygen checks on the resulting inventory
    std::map<int, double> el_b, el_a;
    double qb = 0.0, qa = 0.0;
    for (auto& [sid, mol] : n) {
        auto* s = t.find_species(sid);
        if (!s) continue;
        for (auto& [z, cnt] : s->elements) el_b[z] += cnt * mol;
        qb += s->charge_per_mol * mol;
    }
    for (auto& [sid, mol] : m) {
        auto* s = t.find_species(sid);
        if (!s) continue;
        for (auto& [z, cnt] : s->elements) el_a[z] += cnt * mol;
        qa += s->charge_per_mol * mol;
    }
    double maxres = 0.0;
    for (auto& [z, cnt] : el_b) maxres = std::max(maxres, std::abs(el_a[z] - cnt));
    for (auto& [z, cnt] : el_a) if (!el_b.count(z)) maxres = std::max(maxres, std::abs(cnt));
    out.element_balance_residual = maxres;
    out.charge_balance_residual = std::abs(qa - qb);
    out.mass_before_kg = species_mass_kg(t, n);
    out.mass_after_kg = species_mass_kg(t, m);
    out.oxygen_atoms_before = oxygen_atoms(t, n);
    out.oxygen_atoms_after = oxygen_atoms(t, m);
    out.extent_mol = x;
    out.energy_J = -r.dH_J_per_mol * x;   // >0 exothermic
    if (!finite(out.energy_J) || !finite(out.mass_after_kg)) { out.code = "overflow"; return out; }
    ch.chemical_J -= out.energy_J;
    ch.heat_released_J += out.energy_J;
    n = std::move(m);
    out.ok = true;
    out.code = "ok";
    return out;
}

// ------------------------------------------------------------------ catalog phase model
struct MaterialThermal {
    std::string id, source;
    bool synthetic = false;
    double T_melt_K = 0.0, T_boil_K = 0.0;
    double cp_solid = 0.0, cp_liquid = 0.0, cp_gas = 0.0;   // J/(kg K)
    double L_fusion = 0.0, L_vaporization = 0.0;             // J/kg
    double density = 0.0;                                    // kg/m^3
};

// Exact values from materials.csv (sha256 4d1e1bbb...).  No value is invented.
inline std::map<std::string, MaterialThermal> make_materials() {
    std::map<std::string, MaterialThermal> m;
    m["Water"] = {"Water", "materials.csv row Water; sha256 4d1e1bbb3b743a708445640bb374fa2e36d39ca77a4e2971c84b5c19acaf8a69",
                  false, 273.0, 373.0, 2217.0, 4217.0, 2067.0, 350016.0, 2350080.0, 1000.0};
    m["Ice"] = {"Ice", "materials.csv row Ice; sha256 4d1e1bbb3b743a708445640bb374fa2e36d39ca77a4e2971c84b5c19acaf8a69",
                false, 273.15, 373.15, 2230.0, 4230.0, 2072.0, 351552.0, 2357760.0, 917.0};
    m["StarIron"] = {"StarIron", "materials.csv row StarIron; sha256 4d1e1bbb3b743a708445640bb374fa2e36d39ca77a4e2971c84b5c19acaf8a69",
                     false, 1811.0, 0.0, 830.0, 1042.0, 812.0, 356000.0, 3472000.0, 7800.0};
    m["NativeCopper"] = {"NativeCopper", "materials.csv row NativeCopper; sha256 4d1e1bbb3b743a708445640bb374fa2e36d39ca77a4e2971c84b5c19acaf8a69",
                         false, 1500.0, 0.0, 752.0, 908.0, 637.0, 307425.0, 2889100.0, 8960.0};
    m["Coal"] = {"Coal", "materials.csv row Coal; sha256 4d1e1bbb3b743a708445640bb374fa2e36d39ca77a4e2971c84b5c19acaf8a69",
                 false, 1500.0, 0.0, 810.0, 925.0, 552.0, 410190.0, 3101900.0, 1350.0};
    return m;
}

// Enthalpy per kg relative to 0 K.  Boiling is only active when T_boil > 0
// (StarIron/NativeCopper/Coal have t_boil = 0 in the catalog: no boiling leg).
inline double phase_enthalpy(const MaterialThermal& m, double T, std::string* err = nullptr) {
    if (!(T > 0.0) || !finite(T)) { if (err) *err = "temperature_nonpositive"; return 0.0; }
    if (!(m.T_melt_K > 0.0) || !(m.cp_solid > 0.0) || !(m.cp_liquid > 0.0)) {
        if (err) *err = "material_incomplete"; return 0.0;
    }
    const double h_melt = m.cp_solid * m.T_melt_K;
    const double h_melt_done = h_melt + m.L_fusion;
    if (T <= m.T_melt_K) return m.cp_solid * T;
    if (m.T_boil_K <= m.T_melt_K) {
        return h_melt_done + m.cp_liquid * (T - m.T_melt_K);
    }
    const double h_boil = h_melt_done + m.cp_liquid * (m.T_boil_K - m.T_melt_K);
    if (T <= m.T_boil_K) return h_melt_done + m.cp_liquid * (T - m.T_melt_K);
    const double h_boil_done = h_boil + m.L_vaporization;
    return h_boil_done + m.cp_gas * (T - m.T_boil_K);
}

inline double phase_temperature(const MaterialThermal& m, double h, std::string* err = nullptr) {
    if (!finite(h) || h < 0.0) { if (err) *err = "enthalpy_invalid"; return 0.0; }
    const double h_melt = m.cp_solid * m.T_melt_K;
    const double h_melt_done = h_melt + m.L_fusion;
    if (h <= h_melt) return h / m.cp_solid;
    if (h <= h_melt_done) return m.T_melt_K;
    if (m.T_boil_K <= m.T_melt_K) return m.T_melt_K + (h - h_melt_done) / m.cp_liquid;
    const double h_boil = h_melt_done + m.cp_liquid * (m.T_boil_K - m.T_melt_K);
    if (h <= h_boil) return m.T_melt_K + (h - h_melt_done) / m.cp_liquid;
    const double h_boil_done = h_boil + m.L_vaporization;
    if (h <= h_boil_done) return m.T_boil_K;
    return m.T_boil_K + (h - h_boil_done) / m.cp_gas;
}

// Oxidation changes electrical conductivity exactly as ChemTuning.h specifies:
// sigma = elec * (1 - loss_per_level * oxidation_level), loss_per_level = 0.1
// (ChemTuning::OxidationConductivityLoss).  oxidation_level is clamped-checked,
// not silently clamped.
inline double oxidized_conductivity(double elec, double oxidation_level,
                                    double loss_per_level = 0.1) {
    if (!finite(elec) || !finite(oxidation_level) || !finite(loss_per_level) ||
        oxidation_level < 0.0 || oxidation_level > 1.0 || loss_per_level < 0.0) {
        return std::nan("");
    }
    return elec * (1.0 - loss_per_level * oxidation_level);
}

// Latent part of the specific enthalpy at h (0..L_fusion + L_vaporization).
inline double phase_latent_specific(const MaterialThermal& m, double h) {
    const double h_melt = m.cp_solid * m.T_melt_K;
    const double h_melt_done = h_melt + m.L_fusion;
    double L = 0.0;
    if (h > h_melt) L += std::min(h - h_melt, m.L_fusion);
    if (m.T_boil_K > m.T_melt_K) {
        const double h_boil = h_melt_done + m.cp_liquid * (m.T_boil_K - m.T_melt_K);
        const double h_boil_done = h_boil + m.L_vaporization;
        if (h > h_boil) L += std::min(h - h_boil, m.L_vaporization);
        (void)h_boil_done;
    }
    return L;
}

// ------------------------------------------------------------------ coupled ledger
struct Channels {
    double em_source_J = 0.0;          // source -> circuit (+ in)
    double em_joule_J = 0.0;           // circuit -> heat (booked once into thermo)
    double em_stored_delta_J = 0.0;    // change of stored circuit energy (L/C)
    double spark_J = 0.0;              // inductor energy at an open-circuit break (explicit)
    double chemical_J = 0.0;           // signed stored chemical energy (negative = released)
    double heat_in_J = 0.0;            // accepted heater -> fluid
    double heat_out_J = 0.0;           // fluid -> cooler
    double heat_rejected_hi_J = 0.0;   // offered heat refused at T_max
    double heat_rejected_lo_J = 0.0;   // offered cooling refused at T_min (no energy moved)
    double work_ext_atm_J = 0.0;       // piston -> atmosphere (base p_ext only)
    double gravity_J = 0.0;            // work against gravity = PE change of the load
    double drag_J = 0.0;
    double stop_J = 0.0;
    double q_stop_J = 0.0;
    double phase_latent_delta_J = 0.0; // DECOMPOSITION of dU, not an extra channel
    double ledger_residual_J = 0.0;
    uint64_t steps = 0, reactions = 0, open_events = 0, power_fail_events = 0, restores = 0;

    // Energy that LEFT the closed system (em + thermo + PE) through named channels.
    double outflow() const {
        return -em_source_J + chemical_J + heat_rejected_hi_J + spark_J + heat_out_J +
               work_ext_atm_J + drag_J + stop_J - q_stop_J;
    }
};

struct Coupled {
    thermo::Params base_p;          // p_ext is the base atmosphere pressure
    thermo::State th;
    em::Circuit c;
    Channels ch;
    bool open_circuit = false;
    bool power_failed = false;
    bool gravity_on = false;
    double g = G_STD;
    double load_mass_kg = 0.0;
    double x_ref = 0.0;
    double PE_J = 0.0;
    double baseline_J = 0.0;
    double max_abs_residual_J = 0.0;
    std::map<int, double> inventory;

    thermo::Params effective_params() const {
        thermo::Params p = base_p;
        if (gravity_on && load_mass_kg > 0.0) {
            p.p_ext = base_p.p_ext + load_mass_kg * g / base_p.piston_area;
        }
        return p;
    }
    double closed_energy() const {
        const thermo::Params p = effective_params();
        return em::circuit_stored(c) + thermo::total_energy(p, th) + (gravity_on ? PE_J : 0.0);
    }
    double invariant() const { return closed_energy() + ch.outflow(); }
    double ledger_residual() const { return invariant() - baseline_J; }
    void mark_baseline() { baseline_J = invariant(); }

    void init(const thermo::Params& p, const thermo::State& s, em::Circuit circuit) {
        base_p = p; th = s; c = circuit; ch = Channels{}; open_circuit = false; power_failed = false;
        gravity_on = false; g = G_STD; load_mass_kg = 0.0; x_ref = s.x; PE_J = 0.0;
        max_abs_residual_J = 0.0; inventory.clear();
        mark_baseline();
    }

    double break_circuit() {
        if (open_circuit) return 0.0;
        open_circuit = true; ch.open_events++;
        double spark = 0.0;
        if (c.L > 0.0 && c.I != 0.0) {
            spark = 0.5 * c.L * c.I * c.I;
            c.I = 0.0;   // the inductor current is interrupted; its energy is booked to spark_J
        }
        ch.spark_J += spark;
        return spark;
    }
    void fail_power() {
        if (!power_failed) { power_failed = true; ch.power_fail_events++; }
    }

    // One coupled step.  Q_chem > 0 is heat released by a chemical reaction
    // (the caller has already validated/executed the reaction atomically).
    bool step(double dt, double Vsrc, double Q_cool, double Q_chem, std::string* why = nullptr) {
        auto fail = [&](const char* w) { if (why) *why = w; return false; };
        if (!(dt > 0.0) || !finite(dt)) return fail("bad_dt");
        if (!finite(Vsrc) || !finite(Q_cool) || !finite(Q_chem)) return fail("nonfinite_input");
        if (!(Q_cool >= 0.0)) return fail("negative_cool");
        if (!finite(th.U) || !finite(th.x) || !finite(th.v) || !(th.m_l + th.m_v > 0.0)) return fail("invalid_thermo_state");
        const Coupled backup = *this;

        const thermo::Params pe = effective_params();
        const double e0 = closed_energy();
        const double c0 = em::circuit_stored(c);
        double dE_source = 0.0, dE_joule = 0.0, spark = 0.0;

        if (!open_circuit) {
            const auto cr = em::circuit_step(c, dt, power_failed ? 0.0 : Vsrc);
            if (!cr.ok) { *this = backup; return fail("circuit_step_failed"); }
            if (!finite(cr.residual) || !finite(cr.dE_stored) || !finite(cr.dE_joule)) {
                *this = backup; return fail("circuit_nonfinite");
            }
            dE_source = cr.dE_source; dE_joule = cr.dE_joule;
            ch.em_source_J += cr.dE_source;
            ch.em_joule_J += cr.dE_joule;
            ch.em_stored_delta_J += (em::circuit_stored(c) - c0);
        } else {
            // open circuit: no source, no current; a residual inductor current was
            // already booked by break_circuit()
        }

        const double Q_heater = dE_joule + Q_chem;
        if (!(Q_heater >= 0.0) || !finite(Q_heater)) {
            *this = backup; return fail("negative_heater_energy");
        }
        const auto st = thermo::step(pe, th, dt, Q_heater, Q_cool);
        if (!st.ok) { *this = backup; return fail(st.reason.c_str()); }

        const double dx = th.x - backup.th.x;
        const double A = pe.piston_area;
        const double W_atm = base_p.p_ext * A * dx;
        const double W_grav = (gravity_on && load_mass_kg > 0.0) ? load_mass_kg * g * dx : 0.0;
        const double wscale = std::max(1.0, std::abs(st.W_ext));
        if (std::abs(st.W_ext - (W_atm + W_grav)) > 1e-9 * wscale) {
            *this = backup; return fail("work_split_mismatch");
        }
        if (!gravity_on && W_grav != 0.0) { *this = backup; return fail("gravity_off_nonzero"); }

        const double latent0 = backup.th.m_v * base_p.L0;
        const double latent1 = th.m_v * base_p.L0;

        ch.chemical_J -= Q_chem;
        ch.heat_in_J += st.Q_in;
        ch.heat_out_J += st.Q_out;
        ch.heat_rejected_hi_J += st.Q_rejected_hi;
        ch.heat_rejected_lo_J += st.Q_rejected_lo;
        ch.work_ext_atm_J += W_atm;
        ch.gravity_J += W_grav;
        ch.drag_J += st.E_drag;
        ch.stop_J += st.E_stop;
        ch.q_stop_J += st.Q_stop;
        ch.phase_latent_delta_J += (latent1 - latent0);
        PE_J = (gravity_on && load_mass_kg > 0.0) ? load_mass_kg * g * (th.x - x_ref) : 0.0;
        ch.steps++;

        const double e1 = closed_energy();
        const double rhs = dE_source + Q_chem - st.Q_rejected_hi - spark - st.Q_out - W_atm -
                           st.E_drag - st.E_stop + st.Q_stop;
        const double res = (e1 - e0) - rhs;
        if (!finite(res) || std::abs(res) > 1e-7 * std::max(1.0, std::abs(e1))) {
            *this = backup; return fail("ledger_residual");
        }
        ch.ledger_residual_J = ledger_residual();
        max_abs_residual_J = std::max(max_abs_residual_J, std::abs(ch.ledger_residual_J));
        return true;
    }

    // Execute a reaction atomically together with one step; the reaction energy is
    // passed to the thermal owner exactly once.
    bool react_step(const ReactionTable& tab, int reaction_id, double requested_mol,
                    double dt, double Vsrc, double Q_cool, ReactResult* out, std::string* why = nullptr) {
        const ReactionDef* r = tab.find_reaction(reaction_id);
        if (!r) { if (why) *why = "unknown_reaction"; return false; }
        const Coupled backup = *this;
        std::map<int, double> inv = inventory;
        ReactionChannels rc;
        ReactResult rr = react(tab, *r, inv, requested_mol, rc);
        if (!rr.ok) { if (why) *why = rr.code; return false; }
        if (rr.energy_J < 0.0) { *this = backup; if (why) *why = "endothermic_needs_explicit_source"; return false; }
        inventory = std::move(inv);
        std::string w;
        if (!step(dt, Vsrc, Q_cool, rr.energy_J, &w)) {
            *this = backup; if (why) *why = w; return false;
        }
        ch.reactions++;
        if (out) *out = rr;
        return true;
    }

    // ---------------------------------------------------------------- snapshot
    std::string snapshot() const {
        std::ostringstream o;
        o << "MP03SNAP1\n";
        o << hx(base_p.T0) << ' ' << hx(base_p.T_min) << ' ' << hx(base_p.T_max) << ' ' << hx(base_p.c_l) << ' '
          << hx(base_p.L0) << ' ' << hx(base_p.R_v) << ' ' << hx(base_p.p0) << ' ' << hx(base_p.piston_mass) << ' '
          << hx(base_p.piston_area) << ' ' << hx(base_p.p_ext) << ' ' << hx(base_p.x_min) << ' ' << hx(base_p.x_max) << ' '
          << hx(base_p.piston_drag) << ' ' << (base_p.stop_heat_to_fluid ? 1 : 0) << '\n';
        o << hx(th.m_l) << ' ' << hx(th.m_v) << ' ' << hx(th.T) << ' ' << hx(th.x) << ' ' << hx(th.v) << ' '
          << hx(th.U) << ' ' << hx(th.Q_in) << ' ' << hx(th.Q_out) << ' ' << hx(th.W_gas) << ' '
          << hx(th.W_ext) << ' ' << hx(th.E_drag) << ' ' << hx(th.E_stop) << ' ' << hx(th.Q_stop) << ' '
          << hx(th.Q_rejected_hi) << ' ' << hx(th.Q_rejected_lo) << ' ' << hx(th.m_evap_total) << ' '
          << hx(th.m_cond_total) << ' ' << th.steps << '\n';
        o << hx(c.R) << ' ' << hx(c.L) << ' ' << hx(c.C) << ' ' << hx(c.q) << ' ' << hx(c.I) << ' '
          << hx(c.E_source) << ' ' << hx(c.E_joule) << ' ' << c.steps << '\n';
        o << (open_circuit ? 1 : 0) << ' ' << (power_failed ? 1 : 0) << ' ' << (gravity_on ? 1 : 0) << ' '
          << hx(g) << ' ' << hx(load_mass_kg) << ' ' << hx(x_ref) << ' ' << hx(PE_J) << ' ' << hx(baseline_J) << ' '
          << hx(max_abs_residual_J) << '\n';
        o << hx(ch.em_source_J) << ' ' << hx(ch.em_joule_J) << ' ' << hx(ch.em_stored_delta_J) << ' '
          << hx(ch.spark_J) << ' ' << hx(ch.chemical_J) << ' ' << hx(ch.heat_in_J) << ' ' << hx(ch.heat_out_J) << ' '
          << hx(ch.heat_rejected_hi_J) << ' ' << hx(ch.heat_rejected_lo_J) << ' ' << hx(ch.work_ext_atm_J) << ' '
          << hx(ch.gravity_J) << ' ' << hx(ch.drag_J) << ' ' << hx(ch.stop_J) << ' ' << hx(ch.q_stop_J) << ' '
          << hx(ch.phase_latent_delta_J) << ' ' << hx(ch.ledger_residual_J) << ' '
          << ch.steps << ' ' << ch.reactions << ' ' << ch.open_events << ' ' << ch.power_fail_events << ' '
          << ch.restores << '\n';
        o << inventory.size();
        for (auto& [sid, mol] : inventory) o << ' ' << sid << ' ' << hx(mol);
        o << '\n';
        const std::string body = o.str();
        char tail[32];
        std::snprintf(tail, sizeof tail, "%016llx\n", (unsigned long long)fnv1a(body));
        return body + tail;
    }

    bool restore(const std::string& text, std::string& err) {
        if (text.empty() || text.back() != '\n') { err = "trailing_data"; return false; }
        const size_t nl = text.rfind('\n');
        if (nl == std::string::npos || nl == 0) { err = "no_checksum"; return false; }
        const size_t nl2 = text.rfind('\n', nl - 1);
        if (nl2 == std::string::npos) { err = "no_checksum"; return false; }
        const std::string body = text.substr(0, nl2 + 1);
        const std::string sum = text.substr(nl2 + 1, nl - nl2 - 1);
        char want[32];
        std::snprintf(want, sizeof want, "%016llx", (unsigned long long)fnv1a(body));
        if (sum != want) { err = "checksum"; return false; }
        std::istringstream in(body);
        std::string magic; in >> magic;
        if (magic != "MP03SNAP1") { err = "magic"; return false; }
        Coupled x;
        int shf = 0, grav = 0;
        std::string t;
        auto read_d = [&](double& d) { if (!(in >> t) || !unhx(t, d)) return false; return true; };
        if (!read_d(x.base_p.T0) || !read_d(x.base_p.T_min) || !read_d(x.base_p.T_max) ||
            !read_d(x.base_p.c_l) || !read_d(x.base_p.L0) || !read_d(x.base_p.R_v) ||
            !read_d(x.base_p.p0) || !read_d(x.base_p.piston_mass) || !read_d(x.base_p.piston_area) ||
            !read_d(x.base_p.p_ext) || !read_d(x.base_p.x_min) || !read_d(x.base_p.x_max) ||
            !read_d(x.base_p.piston_drag) || !(in >> shf)) {
            err = "params"; return false;
        }
        x.base_p.stop_heat_to_fluid = (shf != 0);
        if (!read_d(x.th.m_l) || !read_d(x.th.m_v) || !read_d(x.th.T) || !read_d(x.th.x) || !read_d(x.th.v) ||
            !read_d(x.th.U) || !read_d(x.th.Q_in) || !read_d(x.th.Q_out) || !read_d(x.th.W_gas) ||
            !read_d(x.th.W_ext) || !read_d(x.th.E_drag) || !read_d(x.th.E_stop) || !read_d(x.th.Q_stop) ||
            !read_d(x.th.Q_rejected_hi) || !read_d(x.th.Q_rejected_lo) || !read_d(x.th.m_evap_total) ||
            !read_d(x.th.m_cond_total) || !(in >> x.th.steps)) { err = "thermo"; return false; }
        if (!read_d(x.c.R) || !read_d(x.c.L) || !read_d(x.c.C) || !read_d(x.c.q) || !read_d(x.c.I) ||
            !read_d(x.c.E_source) || !read_d(x.c.E_joule) || !(in >> x.c.steps)) { err = "circuit"; return false; }
        int op = 0, pf = 0;
        if (!(in >> op >> pf >> grav) || !read_d(x.g) || !read_d(x.load_mass_kg) || !read_d(x.x_ref) ||
            !read_d(x.PE_J) || !read_d(x.baseline_J) || !read_d(x.max_abs_residual_J)) { err = "flags"; return false; }
        x.open_circuit = (op != 0); x.power_failed = (pf != 0); x.gravity_on = (grav != 0);
        if (!read_d(x.ch.em_source_J) || !read_d(x.ch.em_joule_J) || !read_d(x.ch.em_stored_delta_J) ||
            !read_d(x.ch.spark_J) || !read_d(x.ch.chemical_J) || !read_d(x.ch.heat_in_J) ||
            !read_d(x.ch.heat_out_J) || !read_d(x.ch.heat_rejected_hi_J) || !read_d(x.ch.heat_rejected_lo_J) ||
            !read_d(x.ch.work_ext_atm_J) || !read_d(x.ch.gravity_J) || !read_d(x.ch.drag_J) ||
            !read_d(x.ch.stop_J) || !read_d(x.ch.q_stop_J) || !read_d(x.ch.phase_latent_delta_J) ||
            !read_d(x.ch.ledger_residual_J) || !(in >> x.ch.steps >> x.ch.reactions >> x.ch.open_events >>
                                                x.ch.power_fail_events >> x.ch.restores)) { err = "channels"; return false; }
        size_t ni = 0;
        if (!(in >> ni) || ni > 100000) { err = "inventory"; return false; }
        for (size_t i = 0; i < ni; ++i) {
            int sid = 0; double mol = 0.0;
            if (!(in >> sid) || !read_d(mol)) { err = "inventory_entry"; return false; }
            x.inventory[sid] = mol;
        }
        x.ch.restores++;
        *this = x;
        return true;
    }
};

// Channel table rows actually executed (for the report/JSON).
struct ChannelRow {
    std::string name, unit, kind;
    bool executed = false;
    double value = 0.0;
    uint64_t events = 0;
};

inline std::vector<ChannelRow> channel_table(const Channels& ch) {
    std::vector<ChannelRow> v;
    auto add = [&](const char* name, const char* kind, double val, uint64_t ev) {
        ChannelRow r; r.name = name; r.unit = "J"; r.kind = kind; r.value = val;
        r.executed = (std::abs(val) > 0.0) || ev > 0; r.events = ev;
        v.push_back(r);
    };
    add("em_source", "source->circuit", ch.em_source_J, ch.steps);
    add("em_joule", "circuit->heat (booked once)", ch.em_joule_J, ch.steps);
    add("em_stored_delta", "circuit storage (L/C)", ch.em_stored_delta_J, ch.steps);
    add("spark", "open-circuit inductor dump", ch.spark_J, ch.open_events);
    add("chemical", "stored chemical energy (signed)", ch.chemical_J, ch.reactions);
    add("heat_in", "heater->fluid accepted", ch.heat_in_J, ch.steps);
    add("heat_out", "fluid->cooler", ch.heat_out_J, ch.steps);
    add("heat_rejected_hi", "refused at T_max", ch.heat_rejected_hi_J, ch.steps);
    add("heat_rejected_lo", "refused at T_min (no transfer)", ch.heat_rejected_lo_J, ch.steps);
    add("work_ext_atm", "piston->atmosphere", ch.work_ext_atm_J, ch.steps);
    add("gravity", "work against gravity = dPE", ch.gravity_J, ch.steps);
    add("drag", "viscous dissipation", ch.drag_J, ch.steps);
    add("stop", "stop/frame absorption", ch.stop_J, ch.steps);
    add("q_stop", "stop->fluid return", ch.q_stop_J, ch.steps);
    add("phase_latent_delta", "DECOMPOSITION of dU (not a source)", ch.phase_latent_delta_J, ch.steps);
    add("ledger_residual", "closed_energy + outflow - baseline", ch.ledger_residual_J, ch.steps);
    return v;
}

}  // namespace mp
