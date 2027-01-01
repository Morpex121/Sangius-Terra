// POST-OPUS HAIKU · PROBES/r13_r04_compat.cpp
// R04 compatibility: State layout, hash_state, matter_transfer::state_digest and the
// sidecar round trip must be bit-identical to the accepted Q2 scratch (0001..0005).
// The ledger is not part of State and is not serialized, so the candidate must not move
// any digest or snapshot byte.
#include "uct.hpp"
#include "matter_transfer.hpp"
#include <cstdio>
#include <fstream>
#include <string>
using namespace uct;
static State body(double m, double U, double T, double V) {
    State s; s.mass_kg=m; s.internal_energy_J=U; s.temperature_K=T; s.volume_m3=V;
    s.inertia_kgm2.m[0][0]=s.inertia_kgm2.m[1][1]=s.inertia_kgm2.m[2][2]=1.0;
    s.mode=CompositionMode::Known; s.composition={SpeciesAmount{1,m}}; s.owner_id=3; s.state_id=7;
    return s;
}
int main(){
    State a = body(1.0, 1000.0, 300.0, 2e-3);
    State b = body(2.0, 2500.0, 310.0, 3e-3);
    const unsigned long long ha = hash_state(a), hb = hash_state(b);
    const unsigned long long da = mt::state_digest(a), db = mt::state_digest(b);
    // sidecar round trip (same layout as rep_tests R06)
    const std::string path = "/tmp/r04_compat_sidecar.txt";
    { std::ofstream f(path); f.precision(17);
      f << "uct-state-v1\n" << a.mass_kg << " " << a.com_m.x << " " << a.com_m.y << " " << a.com_m.z
        << " " << a.momentum_kgms.x << " " << a.momentum_kgms.y << " " << a.momentum_kgms.z
        << " " << a.angular_momentum_kgm2s.z << " " << a.internal_energy_J << " " << a.charge_C
        << " " << a.temperature_K << " " << a.volume_m3
        << " " << a.inertia_kgm2.m[0][0] << " " << a.inertia_kgm2.m[1][1] << " " << a.inertia_kgm2.m[2][2] << "\n"; }
    std::ifstream in(path); std::string magic; in >> magic; State q;
    in >> q.mass_kg >> q.com_m.x >> q.com_m.y >> q.com_m.z >> q.momentum_kgms.x >> q.momentum_kgms.y >>
        q.momentum_kgms.z >> q.angular_momentum_kgm2s.z >> q.internal_energy_J >> q.charge_C >>
        q.temperature_K >> q.volume_m3 >> q.inertia_kgm2.m[0][0] >> q.inertia_kgm2.m[1][1] >> q.inertia_kgm2.m[2][2];
    // the sidecar layout carries no owner_id/state_id/composition, so compare the
    // transported fields (bit-exact) and validity, not hash_state across the two states.
    const bool rt = magic=="uct-state-v1" && validate(q).empty() &&
                    q.mass_kg==a.mass_kg && q.temperature_K==a.temperature_K &&
                    q.internal_energy_J==a.internal_energy_J && q.charge_C==a.charge_C &&
                    q.volume_m3==a.volume_m3 && q.com_m.x==a.com_m.x && q.com_m.y==a.com_m.y &&
                    q.com_m.z==a.com_m.z && q.inertia_kgm2.m[0][0]==a.inertia_kgm2.m[0][0] &&
                    q.inertia_kgm2.m[1][1]==a.inertia_kgm2.m[1][1] &&
                    q.inertia_kgm2.m[2][2]==a.inertia_kgm2.m[2][2];
    std::printf("COMPAT hash_a=%016llx hash_b=%016llx digest_a=%016llx digest_b=%016llx sidecar=%d\n",
                ha, hb, da, db, (int)rt);
    return 0;
}
