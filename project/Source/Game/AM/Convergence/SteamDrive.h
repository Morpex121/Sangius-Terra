#pragma once
#pragma push_macro("PI")
#undef PI
#include "../../Physics/ThermalRadiation.h"
#include "em_core.hpp"
#include "thermo_cycle.hpp"
#pragma pop_macro("PI")

// Optional sealed station attachment. The chamber owns 20 g of water;
// neither the basin nor forecast tiles own any part of this inventory.
namespace TerraDrive
{
constexpr double PowerW = 2000.;
constexpr double MassKg = .02;
template<typename Record>
bool Valid(const Record& D)
{
    if (!(D.X >= .01 && D.X <= 1. && D.Vapor >= 0. && D.Vapor <= MassKg &&
          D.Kelvin >= 273.15 && D.Kelvin <= 647. && D.Heat >= 0. && D.Stop >= 0. &&
          D.RadiatedJ >= 0. && std::isfinite(D.RadiatedJ) &&
          D.Elapsed >= 0. && D.Heat <= D.Elapsed * PowerW + .00001 &&
          std::isfinite(D.Elapsed) && std::isfinite(D.Heat))) return false;
    const thermo::Params P;
    const double U = thermo::fluid_energy(P,MassKg,D.Vapor,D.Kelvin);
    return std::abs(D.Energy-U) <= .00001 &&
        std::abs(D.Work-P.p_ext*P.piston_area*(D.X-P.x_min)) <= .00001 &&
        std::abs(D.Energy + .5*P.piston_mass*D.Speed*D.Speed + D.Stop + D.Work + D.RadiatedJ-D.Heat) <= .0001;
}
template<typename Record>
double Pressure(const Record& D)
{
    thermo::State S;
    S.m_v=D.Vapor; S.x=D.X; S.T=D.Kelvin;
    return thermo::pressure({},S);
}
// Each call ends at the world's supplied boundary, including switching events.
// Over-budget intervals fail explicitly and leave the owning record unchanged.
template<typename Record>
bool Advance(Record& D, double Seconds, bool Powered)
{
    if (!Valid(D) || !(Seconds>0. && Seconds<=.64)) return false;
    const int Count = int(std::ceil(Seconds/.005));
    const double Dt = Seconds/Count;
    thermo::Params P;
    auto S = thermo::make_state(P,MassKg-D.Vapor,D.Vapor,D.Kelvin,D.X,D.Speed);
    S.U=D.Energy;
    em::Circuit Circuit;
    Circuit.R=20.;
    for (int I=0; I<Count; ++I)
    {
        const auto Current=em::circuit_step(Circuit,Dt,Powered ? 200. : 0.);
        if (!Current.ok || std::abs(Current.residual)>1.e-10) return false;
        const auto Before=S;
        // The OFF switch exposes one ideal radiator face to the external
        // reservoir at T0. The chamber stays sealed. Do not book this as
        // heat delivered to an ore body, the basin, or the electrical load.
        const double Excess=std::max(0.,S.T-P.T0);
        const double Out=Powered || Excess==0. ? 0. : std::min(
            P.piston_area*PhysicalUnits::BlackBodyFluxWm2(S.T,P.T0)*Dt,
            MassKg*P.c_l*Excess);
        const auto Step=thermo::step(P,S,Dt,Current.dE_joule,Out);
        if (!Step.ok || Step.Q_rejected_hi>1.e-9 ||
            std::abs(thermo::closure(P,Before,S))>1.e-8 ||
            std::abs(thermo::total_mass(S)-MassKg)>1.e-14) return false;
    }
    auto Next=D;
    Next.Elapsed+=Seconds; Next.Vapor=S.m_v; Next.X=S.x; Next.Speed=S.v;
    Next.Energy=S.U; Next.Kelvin=S.T; Next.Heat+=Circuit.E_source;
    Next.Work+=S.W_ext; Next.Stop+=S.E_stop; Next.RadiatedJ+=S.Q_out;
    if (!Valid(Next)) return false;
    D=Next;
    return true;
}
}
