// SPF-AM-UNIFIED-MATTER-CORE-1 portable C++17 reference core (NO UE dependencies).
// Research candidate only; not production acceptance. SI doubles.
#pragma once
#include <cmath>
#include <stdexcept>
#include <string>
#include <vector>

namespace mc {

struct MatterError : std::runtime_error {
    std::string code;
    MatterError(const std::string& c, const std::string& m) : std::runtime_error(c + ": " + m), code(c) {}
};

struct Props {
    std::string id;
    double density_kg_m3, cp_solid, cp_liquid, cp_gas, t_melt_K, t_boil_K, Lf, Lv, kth;
};

const Props& props_for(const std::string& material_id, bool legacy_water = false);

struct Anchors {
    double cp_s, cp_l, cp_g, tm, tb, lf, lv, hm0, hm1, hb0, hb1;
    bool melt_valid, boil_valid;
};
Anchors anchors_of(const Props& P);
double enthalpy_of_temperature(double T_K, const Props& P);
struct ThermalState {
    double temperature_K;
    std::string phase;
    double solid_fraction, liquid_fraction, gas_fraction;
};
ThermalState state_from_enthalpy(double h, const Props& P);

struct Component {
    std::string material_id;
    double mass_kg;
    double specific_enthalpy_J_per_kg;
    bool legacy_source = false;
    double damage = 0.0;
    double plastic_deformation = 0.0;
};

struct MatterState {
    std::string state_id;
    int revision = 0;
    std::vector<Component> components;
    double volume_m3 = 1e-3;
    double com_m[3] = {0, 0, 0};
    double momentum_kg_m_s[3] = {0, 0, 0};
    double spin_L_kg_m2_s[3] = {0, 0, 0};
    double inertia_kg_m2[3] = {1, 1, 1};
    double omega_rad_s[3] = {0, 0, 0};
    std::vector<std::string> lineage;

    double mass_kg() const;
    double enthalpy_J() const;
    double temperature_K() const;
    ThermalState thermal() const;
    void add_heat(double Q_J);
    double kinetic_energy_J() const;
    bool equal_canonical(const MatterState& o) const;
};

MatterState from_temperature(const std::string& material_id, double mass_kg, double T_K,
                             const std::string& state_id = "mc:body:1", bool legacy_water = false);
double contact_step(MatterState& a, MatterState& b, double dt_s, double conductance_W_per_K);
MatterState merge_inelastic(const MatterState& a, const MatterState& b, const std::string& operation_id);

// Canonical serialization (deterministic, no NaN).
std::string canonical_json(const MatterState& s);

} // namespace mc
