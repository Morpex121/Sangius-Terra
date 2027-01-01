// POST-OPUS HAIKU · PROBES/r09_q2_compat.cpp
// Q2 compatibility: adding the opt-in thermal model and canonical merge must not
// change the digest of a state that carries its default (label) temperature, and
// the state must survive a text sidecar round trip bit-exactly.
#include "uct.hpp"
#include <cstdio>
#include <fstream>
#include <string>
using namespace uct;
static State body(double m, double U, double T, double V, Vec3 com, uint64_t sid) {
    State s; s.mass_kg = m; s.internal_energy_J = U; s.temperature_K = T; s.volume_m3 = V; s.com_m = com;
    s.state_id = sid; s.owner_id = 3;
    s.inertia_kgm2.m[0][0] = s.inertia_kgm2.m[1][1] = s.inertia_kgm2.m[2][2] = 1.0;
    s.mode = CompositionMode::Known;
    s.composition = {SpeciesAmount{1, m}};
    return s;
}
int main() {
    const State a = body(1.0, 1000.0, 300.0, 2e-3, {0, 0, 0}, 7);
    const State b = body(2.0, 2500.0, 310.0, 3e-3, {1, 0, 0}, 8);
    const State c = body(3.0, 4000.0, 320.0, 4e-3, {2, 1, 0}, 9);
    const unsigned long long ha = (unsigned long long)hash_state(a);
    const unsigned long long hb = (unsigned long long)hash_state(b);
    const unsigned long long hc = (unsigned long long)hash_state(c);
    auto m = merge({a, b, c}, Policy::AllowEnergyChannel | Policy::AllowCenterRelax, 1e-9);
    const unsigned long long hm = m.ok ? (unsigned long long)hash_state(m.merged) : 0ULL;
    std::printf("COMPAT hash_a=%016llx hash_b=%016llx hash_c=%016llx hash_merged=%016llx U=%.17g T=%.17g\n",
                ha, hb, hc, hm, m.merged.internal_energy_J, m.merged.temperature_K);
    // sidecar round trip (same layout as rep_tests R06)
    const std::string path = "/tmp/q2_compat_sidecar.txt";
    {
        std::ofstream f(path); f.precision(17);
        f << "uct-state-v1\n" << a.mass_kg << " " << a.com_m.x << " " << a.com_m.y << " " << a.com_m.z
          << " " << a.momentum_kgms.x << " " << a.momentum_kgms.y << " " << a.momentum_kgms.z
          << " " << a.angular_momentum_kgm2s.z << " " << a.internal_energy_J << " " << a.charge_C
          << " " << a.temperature_K << " " << a.volume_m3
          << " " << a.inertia_kgm2.m[0][0] << " " << a.inertia_kgm2.m[1][1] << " " << a.inertia_kgm2.m[2][2] << "\n";
    }
    std::ifstream in(path); std::string magic; in >> magic;
    State q;
    in >> q.mass_kg >> q.com_m.x >> q.com_m.y >> q.com_m.z >> q.momentum_kgms.x >> q.momentum_kgms.y >>
        q.momentum_kgms.z >> q.angular_momentum_kgm2s.z >> q.internal_energy_J >> q.charge_C >>
        q.temperature_K >> q.volume_m3 >> q.inertia_kgm2.m[0][0] >> q.inertia_kgm2.m[1][1] >> q.inertia_kgm2.m[2][2];
    const bool rt = magic == "uct-state-v1" && validate(q).empty() &&
                    q.temperature_K == a.temperature_K && q.internal_energy_J == a.internal_energy_J;
    std::printf("SIDECAR magic=%s roundtrip=%d T=%s\n", magic.c_str(), (int)rt, std::to_string(q.temperature_K).c_str());
    return 0;
}
