// POST-OPUS HAIKU · PROBES/r07_q2_merge_determinism.cpp
// Q2 determinism: merge() must be independent of the order of its parts
// (all permutations -> bit-identical merged state and digest), and repeated
// runs of the same order must be bit-identical.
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
    int fail = 0, total = 0;
    auto rec = [&](const char* id, const char* what, bool ok, const std::string& detail) {
        ++total; if (!ok) ++fail;
        std::printf("[%s] %s %s — %s\n", ok ? "PASS" : "FAIL", id, what, detail.c_str());
    };
    // (1) 3 parts, 6 permutations: U bits, T, hash identical
    {
        std::vector<State> p = {body(1.0, 0.1, 300.0, 1e-3, {0, 0, 0}, 11),
                                body(2.0, 0.2, 310.0, 2e-3, {1, 0, 0}, 22),
                                body(3.0, 0.3, 320.0, 3e-3, {2, 1, 0}, 33)};
        std::vector<int> idx = {0, 1, 2};
        bool first = true, same_u = true, same_t = true, same_h = true;
        unsigned long long u0 = 0, h0 = 0; double t0 = 0;
        int perms = 0;
        do {
            std::vector<State> parts = {p[idx[0]], p[idx[1]], p[idx[2]]};
            auto r = merge(parts, Policy::AllowEnergyChannel | Policy::AllowCenterRelax, 1e-9);
            if (!r.ok) { same_u = same_t = same_h = false; break; }
            const unsigned long long ub = bits(r.merged.internal_energy_J);
            const double tv = r.merged.temperature_K;
            const unsigned long long hv = (unsigned long long)hash_state(r.merged);
            if (first) { first = false; u0 = ub; t0 = tv; h0 = hv; }
            else { if (ub != u0) same_u = false; if (tv != t0) same_t = false; if (hv != h0) same_h = false; }
            ++perms;
        } while (std::next_permutation(idx.begin(), idx.end()));
        rec("R07a", "merge of 3 parts: all 6 permutations give bit-identical U, T, hash_state",
            perms == 6 && same_u && same_t && same_h,
            "perms=" + std::to_string(perms) + " Ubits=" + std::to_string(u0) + " T=" + std::to_string(t0) +
            " hash=" + std::to_string(h0) + " same_U=" + std::to_string((int)same_u) +
            " same_T=" + std::to_string((int)same_t) + " same_hash=" + std::to_string((int)same_h));
    }
    // (2) 4 parts, 24 permutations
    {
        std::vector<State> p = {body(1.0, 0.1, 300.0, 1e-3, {0, 0, 0}, 1),
                                body(2.0, 0.2, 310.0, 2e-3, {1, 0, 0}, 2),
                                body(3.0, 0.3, 320.0, 3e-3, {2, 1, 0}, 3),
                                body(4.0, 0.4, 330.0, 4e-3, {0, 1, 2}, 4)};
        std::vector<int> idx = {0, 1, 2, 3};
        bool first = true, ok = true;
        unsigned long long u0 = 0, h0 = 0; double t0 = 0;
        int perms = 0;
        do {
            std::vector<State> parts = {p[idx[0]], p[idx[1]], p[idx[2]], p[idx[3]]};
            auto r = merge(parts, Policy::AllowEnergyChannel | Policy::AllowCenterRelax, 1e-9);
            if (!r.ok) { ok = false; break; }
            const unsigned long long ub = bits(r.merged.internal_energy_J);
            const double tv = r.merged.temperature_K;
            const unsigned long long hv = (unsigned long long)hash_state(r.merged);
            if (first) { first = false; u0 = ub; t0 = tv; h0 = hv; }
            else if (ub != u0 || tv != t0 || hv != h0) ok = false;
            ++perms;
        } while (std::next_permutation(idx.begin(), idx.end()));
        rec("R07b", "merge of 4 parts: all 24 permutations give bit-identical U, T, hash_state",
            perms == 24 && ok, "perms=" + std::to_string(perms) + " same_all=" + std::to_string((int)ok));
    }
    // (3) merge(a,b) == merge(b,a)
    {
        State a = body(1.0, 500.0, 250.0, 1e-3, {0, 0, 0}, 5);
        State b = body(1.0, 500.0, 350.0, 1e-3, {0, 0, 0}, 6);
        auto m1 = merge({a, b}, Policy::AllowEnergyChannel, 1e-9);
        auto m2 = merge({b, a}, Policy::AllowEnergyChannel, 1e-9);
        const bool ok = m1.ok && m2.ok && m1.merged.temperature_K == m2.merged.temperature_K &&
                        m1.merged.internal_energy_J == m2.merged.internal_energy_J &&
                        hash_state(m1.merged) == hash_state(m2.merged);
        rec("R07c", "merge(a,b) and merge(b,a): identical T, U and hash_state", ok,
            "T1=" + std::to_string(m1.merged.temperature_K) + " T2=" + std::to_string(m2.merged.temperature_K) +
            " hash_eq=" + std::to_string((int)(hash_state(m1.merged) == hash_state(m2.merged))));
    }
    // (4) repeated run determinism (same order, 50 repeats)
    {
        std::vector<State> p = {body(1.0, 0.1, 300.0, 1e-3, {0, 0, 0}, 11),
                                body(2.0, 0.2, 310.0, 2e-3, {1, 0, 0}, 22),
                                body(3.0, 0.3, 320.0, 3e-3, {2, 1, 0}, 33)};
        auto r0 = merge(p, Policy::AllowEnergyChannel | Policy::AllowCenterRelax, 1e-9);
        bool ok = r0.ok;
        for (int i = 0; i < 50 && ok; ++i) {
            auto r = merge(p, Policy::AllowEnergyChannel | Policy::AllowCenterRelax, 1e-9);
            if (!r.ok || hash_state(r.merged) != hash_state(r0.merged) ||
                r.merged.internal_energy_J != r0.merged.internal_energy_J ||
                r.merged.temperature_K != r0.merged.temperature_K) ok = false;
        }
        rec("R07d", "50 repeated merges of the same input: bit-identical every run", ok,
            "hash=" + std::to_string((unsigned long long)hash_state(r0.merged)));
    }
    // (5) energy conservation: merged U == sum of parts U (exact for no KE defect)
    {
        std::vector<State> p = {body(1.0, 0.1, 300.0, 1e-3, {0, 0, 0}, 11),
                                body(2.0, 0.2, 310.0, 2e-3, {1, 0, 0}, 22),
                                body(3.0, 0.3, 320.0, 3e-3, {2, 1, 0}, 33)};
        auto r = merge(p, Policy::AllowEnergyChannel | Policy::AllowCenterRelax, 1e-9);
        const double sum = 0.1 + 0.2 + 0.3;
        rec("R07e", "merged U equals the exact sum of parts U (no KE defect here)",
            r.ok && std::abs(r.merged.internal_energy_J - sum) <= 1e-15 * sum,
            "U=" + std::to_string(r.merged.internal_energy_J) + " sum=" + std::to_string(sum));
    }
    std::printf("TOTAL %d: PASS %d FAIL %d\n", total, total - fail, fail);
    return fail ? 1 : 0;
}
