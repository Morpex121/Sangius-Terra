// POST-OPUS HAIKU · PROBES/r17_m24_m25_unknown_comp_red.cpp
// Stronger reachability for C10-M24/M25: parent with CompositionMode::Unknown
// (empty composition list, valid per uct::validate) and weights whose sum passes
// uct::split's |wsum-1| <= rel_tol with a rounding residual above mt's threshold.
// Unmutated accepted-11 refuses: detail "mass" (M24 line) / "charge" (M25 line).
// M24 mutant (mass line -> if(false)): no species_mass fallback (empty species) -> ok, unbalanced mass split accepted.
// M25 mutant (charge line -> if(false)): no other charge check -> ok, unbalanced charge split accepted.
// Build: g++ -std=c++20 -O2 -ffp-contract=off -fno-fast-math -I <src> -I <conv> file -o r17
#include "matter_transfer.hpp"
#include <cstdio>
#include <vector>
using namespace mt;

static int g_fail = 0;
static void emit(const char* id, bool ok, const char* got, const char* want) {
    std::printf("[%s] %s got=%s want=%s\n", ok ? "PASS" : "FAIL", id, got, want);
    if (!ok) ++g_fail;
}
static uct::State parent_unknown(double mass, double charge) {
    uct::State p; p.mass_kg = mass; p.charge_C = charge; p.internal_energy_J = 100.0;
    p.temperature_K = 300.0; p.volume_m3 = 0.01; p.mode = uct::CompositionMode::Unknown;
    return p;
}
static std::vector<uct::ChildSpec> specs2(double w0, double w1) {
    std::vector<uct::ChildSpec> s(2);
    s[0].weight = w0; s[1].weight = w1;
    for (int i = 0; i < 2; ++i) {
        s[i].com_m = uct::Vec3(0.0, 0.0, 0.0);
        s[i].inertia_kgm2.m[0][0] = s[i].inertia_kgm2.m[1][1] = s[i].inertia_kgm2.m[2][2] = 0.01;
    }
    return s;
}
int main() {
    const double tol = 1e-10;
    {
        auto p = parent_unknown(3.0, 1.0);
        auto sp = specs2(0.2924508938510609, 0.707549106248939);
        const uct::SplitResult sr = uct::split(p, sp, uct::Policy::AllowEnergyChannel, tol);
        const auto r = split_state(p, sp, EnergyPolicy::channel, tol);
        char got[128]; std::snprintf(got, sizeof got, "uct_ok=%d code=%d detail=%s", (int)sr.ok, (int)r.code, r.detail.c_str());
        const bool ok = sr.ok && r.code == Code::invalid_state && r.detail == "mass";
        emit("R17a M24 unknown-composition mass residual refused with detail=mass", ok, got, "uct_ok=1 code=2 detail=mass");
    }
    {
        auto p = parent_unknown(2.0, 10.0);
        auto sp = specs2(0.4008610855236619, 0.5991389145763379);
        const uct::SplitResult sr = uct::split(p, sp, uct::Policy::AllowEnergyChannel, tol);
        const auto r = split_state(p, sp, EnergyPolicy::channel, tol);
        char got[128]; std::snprintf(got, sizeof got, "uct_ok=%d code=%d detail=%s", (int)sr.ok, (int)r.code, r.detail.c_str());
        const bool ok = sr.ok && r.code == Code::invalid_state && r.detail == "charge";
        emit("R17b M25 unknown-composition charge residual refused with detail=charge", ok, got, "uct_ok=1 code=2 detail=charge");
    }
    std::printf("TOTAL 2: FAIL %d\n", g_fail);
    return g_fail ? 1 : 0;
}
