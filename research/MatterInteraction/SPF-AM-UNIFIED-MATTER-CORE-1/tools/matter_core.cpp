#include "matter_core.hpp"
#include <algorithm>
#include <iomanip>
#include <sstream>

namespace mc {

static const Props WATER_APPROVED{"Water", 1000.0, 2217.0, 4217.0, 2067.0, 273.0, 373.0, 350016.0, 2350080.0, 0.6};
static const Props WATER_LEGACY{"Water", 1000.0, 2090.0, 4217.0, 2020.0, 273.15, 373.15, 334000.0, 2260000.0, 0.6};
static const Props COPPER_APPROVED{"Copper", 8960.0, 889.0, 1153.0, 973.0, 1358.0, 0.0, 493136.0, 6921350.0, 401.0};
static const Props GRANITE_APPROVED{"Granite", 2700.0, 769.0, 852.0, 462.0, 1500.0, 0.0, 369090.0, 2690900.0, 2.5};

const Props& props_for(const std::string& id, bool legacy_water) {
    if (id == "Water") return legacy_water ? WATER_LEGACY : WATER_APPROVED;
    if (id == "Copper") return COPPER_APPROVED;
    if (id == "Granite") return GRANITE_APPROVED;
    throw MatterError("UNKNOWN_MATERIAL", id);
}

Anchors anchors_of(const Props& P) {
    Anchors A{};
    A.cp_s = P.cp_solid; A.cp_l = P.cp_liquid; A.cp_g = P.cp_gas;
    A.tm = P.t_melt_K; A.tb = P.t_boil_K; A.lf = P.Lf; A.lv = P.Lv;
    A.melt_valid = A.tm > 0.0;
    A.boil_valid = (A.tb > 0.0) && (!A.melt_valid || A.tb > A.tm);
    A.hm0 = A.melt_valid ? A.cp_s * A.tm : 0.0;
    A.hm1 = A.melt_valid ? A.hm0 + A.lf : 0.0;
    if (A.melt_valid && A.boil_valid) {
        A.hb0 = A.hm1 + A.cp_l * (A.tb - A.tm);
        A.hb1 = A.hb0 + A.lv;
    } else if (A.boil_valid && !A.melt_valid) {
        A.hb0 = A.cp_l * A.tb;
        A.hb1 = A.hb0 + A.lv;
    } else {
        A.hb0 = A.hm1; A.hb1 = A.hm1;
    }
    return A;
}

double enthalpy_of_temperature(double T_K, const Props& P) {
    if (!std::isfinite(T_K) || T_K < 0.0) throw MatterError("INVALID_TEMPERATURE", "T");
    Anchors A = anchors_of(P);
    if (!A.melt_valid) {
        if (!A.boil_valid || T_K <= A.tb) return A.cp_l * T_K;
        return A.hb1 + A.cp_g * (T_K - A.tb);
    }
    if (T_K <= A.tm) return A.cp_s * T_K;
    if (!A.boil_valid || T_K <= A.tb) return A.hm1 + A.cp_l * (T_K - A.tm);
    return A.hb1 + A.cp_g * (T_K - A.tb);
}

ThermalState state_from_enthalpy(double h, const Props& P) {
    if (!std::isfinite(h) || h < 0.0) throw MatterError("INVALID_ENTHALPY", "h");
    Anchors A = anchors_of(P);
    ThermalState s{};
    if (!A.melt_valid) {
        if (!A.boil_valid || h < A.hb0) {
            s = {h / A.cp_l, "Liquid", 0.0, 1.0, 0.0};
        } else if (h < A.hb1) {
            double g = (h - A.hb0) / A.lv;
            s = {A.tb, "Liquid", 0.0, 1.0 - g, g};
        } else {
            s = {A.tb + (h - A.hb1) / A.cp_g, "Gas", 0.0, 0.0, 1.0};
        }
        return s;
    }
    if (h < A.hm0) {
        return {h / A.cp_s, "Solid", 1.0, 0.0, 0.0};
    }
    if (h < A.hm1) {
        double sf = A.lf > 0 ? (A.hm1 - h) / A.lf : 1.0;
        sf = std::max(0.0, std::min(1.0, sf));
        return {A.tm, "Solid", sf, 1.0 - sf, 0.0};
    }
    if (!A.boil_valid || h < A.hb0) {
        return {A.tm + (h - A.hm1) / A.cp_l, "Liquid", 0.0, 1.0, 0.0};
    }
    if (h < A.hb1) {
        double gf = A.lv > 0 ? (h - A.hb0) / A.lv : 1.0;
        gf = std::max(0.0, std::min(1.0, gf));
        return {A.tb, "Liquid", 0.0, 1.0 - gf, gf};
    }
    return {A.tb + (h - A.hb1) / A.cp_g, "Gas", 0.0, 0.0, 1.0};
}

double MatterState::mass_kg() const {
    double m = 0.0;
    for (const auto& c : components) m += c.mass_kg;
    return m;
}
double MatterState::enthalpy_J() const {
    double h = 0.0;
    for (const auto& c : components) h += c.mass_kg * c.specific_enthalpy_J_per_kg;
    return h;
}
ThermalState MatterState::thermal() const {
    if (components.empty()) throw MatterError("INVALID_STATE", "no components");
    const auto& c = components[0];
    return state_from_enthalpy(c.specific_enthalpy_J_per_kg, props_for(c.material_id, c.legacy_source));
}
double MatterState::temperature_K() const { return thermal().temperature_K; }

void MatterState::add_heat(double Q_J) {
    if (!std::isfinite(Q_J)) throw MatterError("NONFINITE_HEAT", "Q");
    double m = mass_kg();
    if (m <= 0.0) throw MatterError("INVALID_MASS", "mass");
    for (const auto& c : components) {
        double dh = Q_J * (c.mass_kg / m) / c.mass_kg;
        if (c.specific_enthalpy_J_per_kg + dh < 0.0)
            throw MatterError("REFUSED_NEGATIVE_ENTHALPY", "below reference state");
    }
    for (auto& c : components) c.specific_enthalpy_J_per_kg += Q_J * (c.mass_kg / m) / c.mass_kg;
    revision += 1;
}

double MatterState::kinetic_energy_J() const {
    double m = mass_kg();
    if (m <= 0) throw MatterError("INVALID_MASS", "mass");
    double tr = 0.5 * (momentum_kg_m_s[0]*momentum_kg_m_s[0] + momentum_kg_m_s[1]*momentum_kg_m_s[1] + momentum_kg_m_s[2]*momentum_kg_m_s[2]) / m;
    double rot = 0.0;
    for (int i = 0; i < 3; ++i) rot += 0.5 * inertia_kg_m2[i] * omega_rad_s[i] * omega_rad_s[i];
    return tr + rot;
}

bool MatterState::equal_canonical(const MatterState& o) const {
    if (state_id != o.state_id || revision != o.revision || volume_m3 != o.volume_m3) return false;
    if (components.size() != o.components.size()) return false;
    for (size_t i = 0; i < components.size(); ++i) {
        const auto& a = components[i]; const auto& b = o.components[i];
        if (a.material_id != b.material_id || a.mass_kg != b.mass_kg ||
            a.specific_enthalpy_J_per_kg != b.specific_enthalpy_J_per_kg ||
            a.legacy_source != b.legacy_source || a.damage != b.damage ||
            a.plastic_deformation != b.plastic_deformation) return false;
    }
    for (int i = 0; i < 3; ++i) {
        if (com_m[i] != o.com_m[i] || momentum_kg_m_s[i] != o.momentum_kg_m_s[i] ||
            spin_L_kg_m2_s[i] != o.spin_L_kg_m2_s[i] || inertia_kg_m2[i] != o.inertia_kg_m2[i] ||
            omega_rad_s[i] != o.omega_rad_s[i]) return false;
    }
    return lineage == o.lineage;
}

MatterState from_temperature(const std::string& material_id, double mass_kg, double T_K,
                             const std::string& state_id, bool legacy_water) {
    if (!std::isfinite(mass_kg) || mass_kg <= 0.0) throw MatterError("INVALID_MASS", "mass");
    const Props& P = props_for(material_id, legacy_water);
    double h = enthalpy_of_temperature(T_K, P);
    MatterState s;
    s.state_id = state_id;
    s.components.push_back(Component{material_id, mass_kg, h, legacy_water, 0.0, 0.0});
    s.volume_m3 = mass_kg / P.density_kg_m3;
    return s;
}

double contact_step(MatterState& a, MatterState& b, double dt_s, double conductance_W_per_K) {
    if (dt_s <= 0 || conductance_W_per_K < 0) throw MatterError("INVALID_CONTACT_PARAM", "dt/conductance");
    double Ta = a.temperature_K(), Tb = b.temperature_K();
    double dT = Ta - Tb;
    if (dT == 0.0 || conductance_W_per_K == 0.0) return 0.0;
    double Q = conductance_W_per_K * dT * dt_s;
    if (Q > 0) { a.add_heat(-Q); b.add_heat(Q); }
    else { Q = -Q; b.add_heat(-Q); a.add_heat(Q); }
    return Q;
}

MatterState merge_inelastic(const MatterState& a, const MatterState& b, const std::string& operation_id) {
    double ma = a.mass_kg(), mb = b.mass_kg();
    if (ma <= 0 || mb <= 0) throw MatterError("INVALID_MASS", "merge parts");
    double m = ma + mb;
    MatterState out;
    out.state_id = "mc:merge:" + operation_id;
    out.momentum_kg_m_s[0] = a.momentum_kg_m_s[0] + b.momentum_kg_m_s[0];
    out.momentum_kg_m_s[1] = a.momentum_kg_m_s[1] + b.momentum_kg_m_s[1];
    out.momentum_kg_m_s[2] = a.momentum_kg_m_s[2] + b.momentum_kg_m_s[2];
    for (int i = 0; i < 3; ++i) out.com_m[i] = (ma * a.com_m[i] + mb * b.com_m[i]) / m;
    double da2 = 0.0, db2 = 0.0;
    for (int i = 0; i < 3; ++i) {
        da2 += (a.com_m[i] - out.com_m[i]) * (a.com_m[i] - out.com_m[i]);
        db2 += (b.com_m[i] - out.com_m[i]) * (b.com_m[i] - out.com_m[i]);
    }
    for (int i = 0; i < 3; ++i) out.inertia_kg_m2[i] = a.inertia_kg_m2[i] + b.inertia_kg_m2[i] + ma * da2 + mb * db2;
    double Kb = a.kinetic_energy_J() + b.kinetic_energy_J();
    double Ka = 0.5 * (out.momentum_kg_m_s[0]*out.momentum_kg_m_s[0] + out.momentum_kg_m_s[1]*out.momentum_kg_m_s[1] + out.momentum_kg_m_s[2]*out.momentum_kg_m_s[2]) / m;
    double Kd = Kb - Ka;
    if (Kd < -1e-9) throw MatterError("REFUSED_ENERGY_CREATION", "K increase");
    Kd = std::max(0.0, Kd);
    if (a.components.size() == 1 && b.components.size() == 1 && a.components[0].material_id == b.components[0].material_id) {
        Component c = a.components[0];
        c.mass_kg = m;
        c.specific_enthalpy_J_per_kg = (ma * a.components[0].specific_enthalpy_J_per_kg + mb * b.components[0].specific_enthalpy_J_per_kg + Kd) / m;
        c.damage = std::max(a.components[0].damage, b.components[0].damage);
        c.plastic_deformation = std::max(a.components[0].plastic_deformation, b.components[0].plastic_deformation);
        out.components.push_back(c);
    } else {
        for (const auto& c0 : a.components) {
            Component c = c0; c.specific_enthalpy_J_per_kg += Kd * (c.mass_kg / m) / c.mass_kg; out.components.push_back(c);
        }
        for (const auto& c0 : b.components) {
            Component c = c0; c.specific_enthalpy_J_per_kg += Kd * (c.mass_kg / m) / c.mass_kg; out.components.push_back(c);
        }
    }
    out.volume_m3 = a.volume_m3 + b.volume_m3;
    out.revision = std::max(a.revision, b.revision) + 1;
    out.lineage = a.lineage; out.lineage.push_back(a.state_id);
    for (const auto& s : b.lineage) out.lineage.push_back(s);
    out.lineage.push_back(b.state_id);
    std::sort(out.lineage.begin(), out.lineage.end());
    out.lineage.erase(std::unique(out.lineage.begin(), out.lineage.end()), out.lineage.end());
    return out;
}

std::string canonical_json(const MatterState& s) {
    std::ostringstream o;
    o << std::setprecision(17);
    o << "{\"state_id\":\"" << s.state_id << "\",\"revision\":" << s.revision << ",\"components\":[";
    for (size_t i = 0; i < s.components.size(); ++i) {
        const auto& c = s.components[i];
        if (i) o << ",";
        o << "{\"material_id\":\"" << c.material_id << "\",\"mass_kg\":" << c.mass_kg
          << ",\"specific_enthalpy_J_per_kg\":" << c.specific_enthalpy_J_per_kg
          << ",\"legacy_source\":" << (c.legacy_source ? "true" : "false")
          << ",\"damage\":" << c.damage << ",\"plastic_deformation\":" << c.plastic_deformation << "}";
    }
    o << "],\"volume_m3\":" << s.volume_m3 << ",\"com_m\":[" << s.com_m[0] << "," << s.com_m[1] << "," << s.com_m[2]
      << "],\"momentum_kg_m_s\":[" << s.momentum_kg_m_s[0] << "," << s.momentum_kg_m_s[1] << "," << s.momentum_kg_m_s[2] << "]}";
    return o.str();
}

} // namespace mc
