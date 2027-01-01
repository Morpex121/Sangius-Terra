// POST-OPUS HAIKU · PROBES/r16_m24_m25_boundary_red.cpp
// RED test / regression for C10-M24 (mass line) and C10-M25 (charge line) in
// mt::split_state: floating-point rounding at the uct::split weight-sum boundary
// (|w0+w1-1| <= rel_tol) leaves a residual just above mt's own threshold.
// Unmutated accepted-11 must refuse with detail "mass" / "charge".
// Mutant M24 (mass check -> if(false)) must fail (detail becomes "species_mass" or ok).
// Mutant M25 (charge check -> if(false)) must fail (code becomes ok).
// Build: g++ -std=c++20 -O2 -ffp-contract=off -fno-fast-math -I <src> -I <conv> file -o r16
#include "matter_transfer.hpp"
#include <cstdio>
#include <cstring>
#include <vector>
using namespace mt;

static int g_fail = 0;
static void emit(const char* id, bool ok, const char* got, const char* want) {
    std::printf("[%s] %s got=%s want=%s\n", ok ? "PASS" : "FAIL", id, got, want);
    if (!ok) ++g_fail;
}

static uct::State parent_state(double mass, double charge) {
    uct::State p; p.mass_kg = mass; p.charge_C = charge; p.internal_energy_J = 100.0;
    p.temperature_K = 300.0; p.volume_m3 = 0.01; p.mode = uct::CompositionMode::Known;
    p.composition = {uct::SpeciesAmount{1, mass}};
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
    // Case A: M24 mass line (m=3, q=1, rounding residual > mt mass threshold)
    {
        auto p = parent_state(3.0, 1.0);
        auto sp = specs2(0.2924508938510609, 0.707549106248939);
        const uct::SplitResult sr = uct::split(p, sp, uct::Policy::AllowEnergyChannel, tol);
        const auto r = split_state(p, sp, EnergyPolicy::channel, tol);
        char got[128]; std::snprintf(got, sizeof got, "uct_ok=%d code=%d detail=%s", (int)sr.ok, (int)r.code, r.detail.c_str());
        // Expected on unmutated accepted-11: uct_ok=1, code=invalid_state, detail=mass.
        // On M24: mass check removed -> species_mass catches the same residual, or ok -> FAIL.
        const bool ok = sr.ok && r.code == Code::invalid_state && r.detail == "mass";
        emit("R16a M24 boundary mass residual refused with detail=mass", ok, got, "uct_ok=1 code=2 detail=mass");
    }
    // Case B: M25 charge line (m=2, q=10, rounding residual > mt charge threshold)
    {
        auto p = parent_state(2.0, 10.0);
        auto sp = specs2(0.4008610855236619, 0.5991389145763379);
        const uct::SplitResult sr = uct::split(p, sp, uct::Policy::AllowEnergyChannel, tol);
        const auto r = split_state(p, sp, EnergyPolicy::channel, tol);
        char got[128]; std::snprintf(got, sizeof got, "uct_ok=%d code=%d detail=%s", (int)sr.ok, (int)r.code, r.detail.c_str());
        // Expected on unmutated: uct_ok=1, code=invalid_state, detail=charge.
        // On M25: charge check removed -> no other check catches charge -> code=ok -> FAIL.
        const bool ok = sr.ok && r.code == Code::invalid_state && r.detail == "charge";
        emit("R16b M25 boundary charge residual refused with detail=charge", ok, got, "uct_ok=1 code=2 detail=charge");
    }
    std::printf("TOTAL 2: FAIL %d\n", g_fail);
    return g_fail ? 1 : 0;
}
