// POST-OPUS HAIKU · PROBES/r03_ke_ledger.cpp
// R03/R04 (KE ledger): apply_exchange moves momentum into a body but books no kinetic energy.
// Independent expectation: impulse 10 N*s on 1 kg at rest -> KE = p^2/(2m) = 50 J.
#include "uct.hpp"
#include <cmath>
#include <cstdio>
#include <string>
using namespace uct;

static State body(double m, double U, double T, double V) {
    State s; s.mass_kg = m; s.internal_energy_J = U; s.temperature_K = T; s.volume_m3 = V;
    s.inertia_kgm2.m[0][0] = s.inertia_kgm2.m[1][1] = s.inertia_kgm2.m[2][2] = 1.0;
    return s;
}
static double ke(const State& s) { Derived d; std::string e; if (!derive(s, d, e)) return NAN; return d.kinetic_J; }
int main() {
    {
        State s = body(1.0, 0.0, 300.0, 1e-3);
        Ledger L; std::string code;
        Exchange ex; ex.kind = ExchangeKind::Source; ex.momentum_kgms = {10, 0, 0};
        const bool ok = apply_exchange(s, ex, L, code);
        const double k = ke(s);
        const double unbooked = k - (L.energy_in_J - L.energy_out_J);
        std::printf("R04a ok=%d code=%s KE_after=%.17g ledger.energy_in_J=%.17g ledger.energy_out_J=%.17g unbooked=%.17g P.x=%.17g\n",
                    (int)ok, code.c_str(), k, L.energy_in_J, L.energy_out_J, unbooked, L.momentum_in.x);
        std::printf("R04a verdict=%s (expect ledger to book KE=50 J)\n",
                    std::abs(unbooked) < 1e-9 ? "GREEN" : "DEFECT_REPRODUCED");
    }
    {
        // braking impulse: body moving at 10 m/s (m=1, P=10) stops -> KE drops 50 J
        State s = body(1.0, 0.0, 300.0, 1e-3);
        s.momentum_kgms = {10, 0, 0};
        Ledger L; std::string code;
        Exchange ex; ex.kind = ExchangeKind::Sink; ex.momentum_kgms = {-10, 0, 0};
        const bool ok = apply_exchange(s, ex, L, code);
        std::printf("R04b ok=%d code=%s KE_after=%.17g ledger.energy_in_J=%.17g ledger.energy_out_J=%.17g\n",
                    (int)ok, code.c_str(), ke(s), L.energy_in_J, L.energy_out_J);
    }
    {
        // mass inflow at rest with no momentum: KE stays 0, no unbooked energy
        State s = body(1.0, 1000.0, 300.0, 1e-3);
        Ledger L; std::string code;
        Exchange ex; ex.kind = ExchangeKind::Source; ex.mass_kg = 1.0;
        const bool ok = apply_exchange(s, ex, L, code);
        std::printf("R04c ok=%d code=%s KE_after=%.17g energy_in=%.17g (mass inflow at rest: expect 0)\n",
                    (int)ok, code.c_str(), ke(s), L.energy_in_J);
    }
    {
        // spin: angular impulse on a body with I=1, L=5 -> KE_spin = L^2/(2I) = 12.5 J
        State s = body(1.0, 0.0, 300.0, 1e-3);
        Ledger L; std::string code;
        Exchange ex; ex.kind = ExchangeKind::Source; ex.angular_momentum_kgm2s = {0, 0, 5};
        const bool ok = apply_exchange(s, ex, L, code);
        std::printf("R04d ok=%d code=%s KE_after=%.17g ledger.energy_in_J=%.17g unbooked=%.17g\n",
                    (int)ok, code.c_str(), ke(s), L.energy_in_J, ke(s) - L.energy_in_J);
    }
    return 0;
}
