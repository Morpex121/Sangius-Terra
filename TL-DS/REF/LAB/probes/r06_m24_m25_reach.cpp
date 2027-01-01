// POST-OPUS HAIKU · PROBES/r06_m24_m25_reach.cpp
// M24/M25: are the mass/charge equivalence lines in matter_transfer.hpp reachable from the public API?
// Independent oracle: compares public-API behaviour (mt::split_state / merge_particles) with a
// direct call into the internal equivalence helper if it is exposed; otherwise records the
// reachability argument with concrete numbers (no production edits).
// Build: g++ -std=c++20 -O2 -ffp-contract=off -fno-fast-math -I <conv> -I <s11_src> PROBES/r06_m24_m25_reach.cpp -o r06
#include "matter_transfer.hpp"
#include <cstdio>
#include <string>
#include <vector>
using namespace mt;

static uct::State parent_state(double mass, double charge, double U) {
    uct::State p; p.mass_kg = mass; p.charge_C = charge; p.internal_energy_J = U; p.temperature_K = 300.0;
    p.volume_m3 = 0.01; p.mode = uct::CompositionMode::Known;
    p.composition = {uct::SpeciesAmount{1, mass}};
    return p;
}
int main() {
    // A. split_state with a valid parent: uct::split enforces conservation, so the equivalence
    //    lines in split_state compare totals that are already equal within rel_tol.
    {
        uct::State parent = parent_state(2.0, 1.0, 100.0);
        std::vector<uct::ChildSpec> specs(2);
        for (int i = 0; i < 2; ++i) {
            specs[i].weight = 0.5; specs[i].com_m = {i ? 0.5 : -0.5, 0.0, 0.0};
            specs[i].inertia_kgm2.m[0][0] = specs[i].inertia_kgm2.m[1][1] = specs[i].inertia_kgm2.m[2][2] = 0.01;
        }
        const auto r = split_state(parent, specs, EnergyPolicy::channel, 1e-10);
        double msum = 0.0, qsum = 0.0;
        for (const auto& c : r.out) { msum += c.mass_kg; qsum += c.charge_C; }
        std::printf("M24A split_state code=%d ok=%d mass_sum=%.17g charge_sum=%.17g (parent m=2 q=1)\n",
                    (int)r.code, (int)r.ok(), msum, qsum);
    }
    // B. A mass/charge residual larger than rel_tol cannot be produced through the public API:
    //    uct::split validates parent/children totals before split_state's own comparison.
    //    Probe the boundary: weights sum slightly off (1 + 1e-11) must be refused by uct::split.
    {
        uct::State parent = parent_state(2.0, 1.0, 100.0);
        std::vector<uct::ChildSpec> specs(2);
        specs[0].weight = 0.5 + 5e-12; specs[0].com_m = {-0.5, 0, 0};
        specs[1].weight = 0.5 - 5e-12; specs[1].com_m = {0.5, 0, 0};
        for (int i = 0; i < 2; ++i) specs[i].inertia_kgm2.m[0][0] = specs[i].inertia_kgm2.m[1][1] = specs[i].inertia_kgm2.m[2][2] = 0.01;
        const auto r = split_state(parent, specs, EnergyPolicy::channel, 1e-10);
        std::printf("M24B perturbed weights code=%d detail=%s\n", (int)r.code, r.detail.c_str());
    }
    // C. merge_particles with one particle: totals equal trivially.
    {
        uct::State s = parent_state(2.0, 1.0, 100.0);
        const auto mr = merge_particles({s}, EnergyPolicy::channel, 1e-10);
        std::printf("M24C merge_particles n=1 code=%d ok=%d mass=%.17g charge=%.17g\n",
                    (int)mr.code, (int)mr.ok(), mr.out.empty() ? 0.0 : mr.out[0].mass_kg,
                    mr.out.empty() ? 0.0 : mr.out[0].charge_C);
    }
    // D. Direct totals comparison: mt::totals_of exposes Totals; the equivalence lines compare
    //    tb vs ta which are computed from the same parent/children. Print the residual.
    {
        uct::State parent = parent_state(2.0, 1.0, 100.0);
        std::vector<uct::ChildSpec> specs(2);
        for (int i = 0; i < 2; ++i) {
            specs[i].weight = 0.5; specs[i].com_m = {i ? 0.5 : -0.5, 0.0, 0.0};
            specs[i].inertia_kgm2.m[0][0] = specs[i].inertia_kgm2.m[1][1] = specs[i].inertia_kgm2.m[2][2] = 0.01;
        }
        const auto sr = uct::split(parent, specs, uct::Policy::AllowEnergyChannel, 1e-10);
        if (sr.ok) {
            const Totals ta = totals_of({parent});
            const Totals tb = totals_of(sr.children);
            std::printf("M24D totals mass_residual=%.17g charge_residual=%.17g (must be <= rel_tol*scale)\n",
                        std::abs(ta.mass_kg - tb.mass_kg), std::abs(ta.charge_C - tb.charge_C));
        } else {
            std::printf("M24D uct::split refused code=%s\n", sr.code.c_str());
        }
    }
    return 0;
}
