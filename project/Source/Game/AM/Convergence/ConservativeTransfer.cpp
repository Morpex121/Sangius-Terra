#include "ConservativeTransfer.h"
#pragma push_macro("PI")
#undef PI
#include "uct.hpp"
#include "em_core.hpp"
#include "thermo_cycle.hpp"
#pragma pop_macro("PI")

bool TerraTransfer::AuditCharge(double MassKg, double Kelvin, double Source, double Distributed)
{
    // Project one reservoir only. No mass crosses this boundary and no species are inferred.
    uct::State Input;
    Input.mass_kg = MassKg;
    Input.temperature_K = Kelvin;
    Input.charge_C = Source;
    Input.mode = uct::CompositionMode::Untracked;
    uct::Exchange Out;
    Out.charge_C = -Distributed;
    uct::Ledger Flow;
    std::string Error;
    return uct::apply_exchange(Input, Out, Flow, Error) &&
        std::abs(Input.charge_C) <= 2. * std::numeric_limits<float>::epsilon() * std::abs(Source);
}

bool TerraTransfer::SplitCharge(float Charge, double VolumeA, double VolumeB, float& A, float& B)
{
    const double Total = VolumeA + VolumeB;
    if (&A == &B || !std::isfinite(Charge) || !(VolumeA > 0 && VolumeB > 0) || !std::isfinite(Total)) return false;
    const float First = float(Charge * (VolumeA / Total));
    const float Second = Charge - First;
    if (!std::isfinite(Second) || std::abs(double(First) + Second - Charge) >
        2.0 * std::numeric_limits<float>::epsilon() * std::abs(double(Charge))) return false;
    A = First;
    B = Second;
    return true;
}

double TerraTransfer::JouleHeat(double Conductance, double VoltageSquaredSeconds, double Seconds)
{
    if (!(Conductance > 0 && Seconds > 0 && VoltageSquaredSeconds > 0) ||
        !std::isfinite(Conductance) || !std::isfinite(Seconds) || !std::isfinite(VoltageSquaredSeconds)) return 0.;
    // Edge potentials are piecewise constant. RMS preserves their integral across local substeps.
    em::Circuit Edge;
    Edge.R = 1. / Conductance;
    const auto Flow = em::circuit_step(Edge, Seconds, std::sqrt(VoltageSquaredSeconds / Seconds));
    return Flow.ok && std::isfinite(Flow.dE_joule) && std::abs(Flow.residual) <=
        1.e-14 + 1.e-10 * Flow.dE_joule ? Flow.dE_joule : 0.;
}

double TerraTransfer::SteamPressure(double Moles, double Kelvin, double VolumeM3, double GasConstant)
{
    if (!(Moles > 0 && Kelvin > 0 && VolumeM3 > 0 && GasConstant > 0)) return 0.;
    constexpr double WaterKgPerMol = .01801528;
    thermo::Params Gas;
    Gas.piston_area = 1.;
    Gas.R_v = GasConstant / WaterKgPerMol;
    thermo::State Cell;
    Cell.x = VolumeM3;
    Cell.m_v = Moles * WaterKgPerMol;
    Cell.T = Kelvin;
    const double Pressure = thermo::pressure(Gas, Cell);
    return std::isfinite(Pressure) ? Pressure : 0.;
}
