// POST-OPUS HAIKU · PROBES/r02_temperature_merge.cpp
// R02 (Q2): (a) temperature_K does not follow U under apply_exchange;
//           (b) merge() is order-dependent: temperature = parts.front().T, digest differs per permutation;
//           (c) internal_energy_J sum is not associative (1 ULP differences).
// Independent: prints raw bit patterns; ORACLE/oracle_r02.py re-derives them in Python.
#include "uct.hpp"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
using namespace uct;

static unsigned long long bits(double d) { unsigned long long u; std::memcpy(&u, &d, 8); return u; }
static State body(double m, double U, double T, double V, Vec3 com, uint64_t sid) {
    State s; s.mass_kg = m; s.internal_energy_J = U; s.temperature_K = T; s.volume_m3 = V; s.com_m = com;
    s.state_id = sid;
    s.inertia_kgm2.m[0][0] = s.inertia_kgm2.m[1][1] = s.inertia_kgm2.m[2][2] = 1.0;
    return s;
}
int main() {
    // (a) exchange: U x51, T unchanged
    {
        State s = body(1.0, 1000.0, 300.0, 2e-3, {0, 0, 0}, 0);
        Ledger L; Exchange ex; ex.kind = ExchangeKind::Source; ex.internal_energy_J = 50000.0;
        std::string code;
        const bool ok = apply_exchange(s, ex, L, code);
        std::printf("Q2A ok=%d code=%s U_before=1000 U_after=%.17g T_before=300 T_after=%.17g T_follows_U=%d\n",
                    (int)ok, code.c_str(), s.internal_energy_J, s.temperature_K,
                    (int)(s.temperature_K != 300.0));
    }
    // (b) merge: 6 permutations of 3 parts (distinct state_id, T, U)
    {
        std::vector<State> p = {body(1.0, 0.1, 300.0, 1e-3, {0, 0, 0}, 11),
                                body(2.0, 0.2, 310.0, 2e-3, {1, 0, 0}, 22),
                                body(3.0, 0.3, 320.0, 3e-3, {2, 1, 0}, 33)};
        std::vector<int> idx = {0, 1, 2};
        int perm = 0;
        do {
            std::vector<State> parts = {p[idx[0]], p[idx[1]], p[idx[2]]};
            auto r = merge(parts, Policy::AllowEnergyChannel | Policy::AllowCenterRelax, 1e-9);
            std::printf("Q2B perm=%d%d%d ok=%d U=%.17g Ubits=%016llx T=%.17g hash=%016llx\n",
                        idx[0], idx[1], idx[2], (int)r.ok, r.merged.internal_energy_J,
                        bits(r.merged.internal_energy_J), r.merged.temperature_K,
                        (unsigned long long)hash_state(r.merged));
            ++perm;
        } while (std::next_permutation(idx.begin(), idx.end()));
    }
    // (c) split copies T; then exchange changes U of one child; T stale
    {
        State parent = body(1.0, 1000.0, 300.0, 2e-3, {0, 0, 0}, 7);
        std::vector<ChildSpec> cs(2);
        for (int i = 0; i < 2; ++i) {
            cs[i].weight = 0.5; cs[i].com_m = {i ? 0.5 : -0.5, 0, 0};
            cs[i].inertia_kgm2.m[0][0] = cs[i].inertia_kgm2.m[1][1] = cs[i].inertia_kgm2.m[2][2] = 1.0;
            cs[i].volume_m3 = 1e-3;
        }
        auto sr = split(parent, cs, Policy::AllowEnergyChannel, 1e-9);
        std::printf("Q2C split_ok=%d children=%zu", (int)sr.ok, sr.children.size());
        if (sr.ok && sr.children.size() == 2) {
            State c0 = sr.children[0];
            Ledger L; Exchange ex; ex.internal_energy_J = 9000.0; ex.kind = ExchangeKind::Source;
            std::string code;
            apply_exchange(c0, ex, L, code);
            std::printf(" child0 U=%.17g T=%.17g (T copied from parent, not derived)", c0.internal_energy_J,
                        c0.temperature_K);
        }
        std::printf("\n");
    }
    // (d) stale T in merge: parts with same U/m but different T -> merged T = parts.front().T
    {
        State a = body(1.0, 500.0, 250.0, 1e-3, {0, 0, 0}, 5);
        State b = body(1.0, 500.0, 350.0, 1e-3, {0, 0, 0}, 6);
        auto m1 = merge({a, b}, Policy::AllowEnergyChannel, 1e-9);
        auto m2 = merge({b, a}, Policy::AllowEnergyChannel, 1e-9);
        std::printf("Q2D merge(a,b) T=%.17g hash=%016llx | merge(b,a) T=%.17g hash=%016llx | equal_T=%d equal_hash=%d\n",
                    m1.merged.temperature_K, (unsigned long long)hash_state(m1.merged),
                    m2.merged.temperature_K, (unsigned long long)hash_state(m2.merged),
                    (int)(m1.merged.temperature_K == m2.merged.temperature_K),
                    (int)(hash_state(m1.merged) == hash_state(m2.merged)));
    }
    return 0;
}
