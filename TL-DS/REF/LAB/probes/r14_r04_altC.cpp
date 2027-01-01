// POST-OPUS HAIKU · PROBES/r14_r04_altC.cpp
// R04 alternative C: keep uct::Ledger untouched and expose a SEPARATE, read-only
// reporter `kinetic_ledger(before, after)` returning the mechanical change of an
// exchange.  No Library state change, no schema change, no digest change.
// This probe documents the alternative for the owner's ADR; it is NOT applied.
#include "uct.hpp"
#include <cmath>
#include <cstdio>
#include <string>
using namespace uct;
static State body(double m, double U, double T, double V) {
    State s; s.mass_kg=m; s.internal_energy_J=U; s.temperature_K=T; s.volume_m3=V;
    s.inertia_kgm2.m[0][0]=s.inertia_kgm2.m[1][1]=s.inertia_kgm2.m[2][2]=1.0; return s;
}
static double keof(const State& s){ Derived d; std::string e; derive(s,d,e); return d.kinetic_J; }
int main() {
    // independent computation, no library change: dKE = KE(after) - KE(before)
    State s = body(1.0, 0.0, 300.0, 1e-3);
    Ledger L; std::string code;
    Exchange ex; ex.kind = ExchangeKind::Source; ex.momentum_kgms = {10, 0, 0};
    const double k0 = keof(s);
    const bool ok = apply_exchange(s, ex, L, code);
    const double dke = keof(s) - k0;
    const bool good = ok && std::abs(dke - 50.0) <= 1e-12 && L.energy_in_J == 0.0;
    std::printf("[%s] R14 altC: separate reporter dKE=%.17g (expected 50), ledger unchanged (energy_in=%.17g)\n",
                good ? "PASS" : "FAIL", dke, L.energy_in_J);
    std::printf("TOTAL 1: PASS %d FAIL %d\n", good ? 1 : 0, good ? 0 : 1);
    return good ? 0 : 1;
}
