// SmsCore.hpp — proposed minimal portable C++ interface/pseudocode for
// STRUCTURAL-MATTER-RD-3 Gate E (offline research; NOT production, NOT compiled
// in this session; the executable reference is src/structural_rd/sms_core.py).
#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace sms_core {

struct SyntheticMaterial {
    double rho_kgm3 = 2500.0;
    double E_Pa = 30e9;
    double nu = 1.0 / 3.0;
    double Gc_target_Jm2 = 300e3; // synthetic, not universal
    double ell_m = 0.04;
};

struct EnergyLedger {
    double W_ext_J = 0.0;
    double K_J = 0.0;
    double U_el_J = 0.0;
    double E_diss_J = 0.0;   // fracture/plastic/contact, physical
    double drift_J = 0.0;    // numerical, never mixed with physical dissipation
    double PE_gravity_J = 0.0;
    double contact_diss_J = 0.0;
};

struct Rod1D {
    std::string state_hash() const;             // deterministic SHA-256
    void static_solve(double left_u, double right_u, EnergyLedger&);
    void wave_step(double dt, double t_end, EnergyLedger&);
};

// Reference-only vector: SI units, deterministic; expected values live in
// results/core_test_vectors.json (produced by sms_core.run_test_vectors()).
struct CoreTestVector {
    std::string name;
    std::vector<double> inputs;
    std::vector<double> outputs;
    std::vector<double> tolerances;
};

// Proposed coupled PDE/PD interface (NOT implemented in C++ here):
//  - FEM (2D plane stress) mechanics with degradation g(d)=(1-d)^2
//  - AT2 phase-field damage with explicit internal length ell_m
//  - state-based PD mechanics with degraded particle stiffness + graph AT2
//  - contact: impulse restitution / Coulomb friction, conserved momentum
//  - adaptive coarse/fine: mass/COM/p/L/H/damage/plastic/lineage/bounds
struct PhaseFieldState {
    std::size_t n_nodes = 0;
    std::vector<double> d;      // [0,1], irreversible
    std::vector<double> H;      // history max psi0
};

struct AdaptiveNode {
    std::uint64_t stable_id = 0;
    std::vector<std::uint64_t> lineage;
    double mass_kg = 0.0;
    std::array<double, 2> com_m{0.0, 0.0};
    std::array<double, 2> momentum_kgms{0.0, 0.0};
    double angular_momentum = 0.0;
    double enthalpy_J = 0.0;
    double damage_max = 0.0;
    double plastic_total = 0.0;
};

// Hard requirements encoded in the interface (fail-closed):
//  - G_f = E_diss_new / A_plane; A_plane = projected one-plane area (Gc=2*gamma_s)
//  - A_actual branching estimate reported separately
//  - same material parameters for calibration/training and holdout
//  - no healing: damage monotone, strength non-increasing
//  - no double counting of interface mass/energy
//  - GPU/UE/RHI estimates must be labelled ESTIMATE_NOT_MEASURED

} // namespace sms_core
