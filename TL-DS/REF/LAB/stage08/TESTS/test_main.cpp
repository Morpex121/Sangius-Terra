// Stage 08_RUNES standalone test suite (no UE, CPU only, single translation unit).
// Deterministic: fixed seeds, tolerances stated with units.
#include "../SOURCE/cpp/rune_engine.hpp"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <random>
#include <algorithm>
#include <tuple>
#include <sstream>

using namespace rune;

static int g_pass = 0, g_fail = 0;
static void check(bool ok, const char* id, const std::string& what) {
    if (ok) { ++g_pass; std::cout << "PASS " << id << " " << what << "\n"; }
    else    { ++g_fail; std::cout << "FAIL " << id << " " << what << "\n"; }
}
static bool near(double a, double b, double relTol, double absTol) {
    return std::fabs(a - b) <= std::max(absTol, relTol * std::max(std::fabs(a), std::fabs(b)));
}
static RuneInstance RI(const char* name, double mag = 1.0) {
    int id = FindRune(name);
    if (id < 0) { std::cout << "FATAL unknown rune " << name << "\n"; std::exit(2); }
    return RuneInstance{id, mag};
}
static std::vector<RuneInstance> CH(std::initializer_list<RuneInstance> l) { return std::vector<RuneInstance>(l); }

// independent restatement of CANON section 7 table (not calling MakeLimits)
static void expectedLimits(double R, int& imp, int& castn, int& rit) {
    if (R < 100.0)      { imp = 3; castn = 0;  rit = 0; }
    else if (R < 200.0) { imp = 4; castn = 5;  rit = 0; }
    else if (R < 400.0) { imp = 5; castn = 10; rit = 15; }
    else                { imp = 6; castn = 12; rit = 15; }
}

int main(int argc, char** argv) {
    const std::string outDir = (argc > 1) ? argv[1] : "RESULTS";
    std::cout << "== 08_RUNES standalone suite ==\n";
    std::cout << "base_sha=" << rune_canon::kBaseSha << " registry_sha=" << rune_canon::kRegistrySha << "\n";

    // ---------------- T01 canon table integrity ----------------
    {
        bool ok = rune_canon::kRuneCount == 44 && rune_canon::kChannelCount == 15;
        std::vector<std::string> names;
        for (int i = 0; i < rune_canon::kRuneCount; ++i) names.push_back(rune_canon::kTable[i].canon_name);
        std::sort(names.begin(), names.end());
        ok = ok && (std::unique(names.begin(), names.end()) - names.begin()) == 44;
        // parity against the shipped registry CSV
        std::ifstream f(std::string("SOURCE/data/runes44.csv"));
        std::string line; std::getline(f, line);
        int rows = 0; bool parity = true;
        while (std::getline(f, line)) {
            if (line.empty()) continue;
            std::stringstream ss(line); std::string cell; std::vector<std::string> cells;
            while (std::getline(ss, cell, ',')) cells.push_back(cell);
            if (cells.size() != 16) { parity = false; break; }
            int id = FindRune(cells[0]);
            if (id < 0) { parity = false; break; }
            for (int c = 0; c < 15; ++c)
                if (std::fabs(std::atof(cells[c + 1].c_str()) - rune_canon::kTable[id].delta[c]) > 1e-12)
                    parity = false;
            ++rows;
        }
        check(ok && rows == 44 && parity, "T01", "canon table 44 runes x 15 channels, unique names, CSV parity");
    }

    // ---------------- T02 validation edge cases ----------------
    {
        std::string why;
        check(!ValidateChain({}, &why), "T02a", "empty chain rejected");
        std::vector<RuneInstance> c15(15, RuneInstance{0, 1.0});
        check(ValidateChain(c15, &why), "T02b", "15-rune chain accepted (absolute ceiling)");
        std::vector<RuneInstance> c16(16, RuneInstance{0, 1.0});
        check(!ValidateChain(c16, &why), "T02c", "16-rune chain rejected");
        check(!ValidateChain({RuneInstance{-1, 1.0}}, &why), "T02d", "negative rune id rejected");
        check(!ValidateChain({RuneInstance{44, 1.0}}, &why), "T02e", "rune id 44 rejected");
        check(ValidateChain({RuneInstance{0, 0.1}}, &why), "T02f", "magnitude 0.1 accepted (lower bound)");
        check(!ValidateChain({RuneInstance{0, 0.0999}}, &why), "T02g", "magnitude 0.0999 rejected");
        check(ValidateChain({RuneInstance{0, 10.0}}, &why), "T02h", "magnitude 10 accepted (upper bound)");
        check(!ValidateChain({RuneInstance{0, 10.0001}}, &why), "T02i", "magnitude 10.0001 rejected");
        double nan = std::nan(""), inf = HUGE_VAL;
        check(!ValidateChain({RuneInstance{0, nan}}, &why), "T02j", "NaN magnitude rejected");
        check(!ValidateChain({RuneInstance{0, inf}}, &why), "T02k", "+Inf magnitude rejected");
        check(!ValidateChain({RuneInstance{0, -inf}}, &why), "T02l", "-Inf magnitude rejected");
        check(!ValidateChain({RuneInstance{0, 0.0}}, &why), "T02m", "zero magnitude rejected");
    }

    // ---------------- T03 cast speed table ----------------
    {
        bool ok = true;
        double probes[] = {0.0, 9.99, 99.999, 100.0, 199.999, 200.0, 399.999, 400.0, 1e6};
        for (double R : probes) {
            int imp, castn, rit; expectedLimits(R, imp, castn, rit);
            Limits L = MakeLimits(R);
            ok = ok && L.impulseMax == imp && L.castMax == castn && L.ritualMax == rit;
            ok = ok && (L.ritualUnlocked == (rit > 0)) && (L.menuUnlocked == (R >= 200.0));
        }
        check(ok, "T03a", "limits table matches CANON section 7 thresholds 100/200/400");
        bool sp = true;
        Limits L0 = MakeLimits(10.0);
        sp = sp && ResolveSpeed(3, L0) == Speed::Impulse && ResolveSpeed(4, L0) == Speed::None;
        Limits L1 = MakeLimits(100.0);
        sp = sp && ResolveSpeed(4, L1) == Speed::Impulse && ResolveSpeed(5, L1) == Speed::Cast
                && ResolveSpeed(6, L1) == Speed::None;
        Limits L2 = MakeLimits(200.0);
        sp = sp && ResolveSpeed(5, L2) == Speed::Impulse && ResolveSpeed(10, L2) == Speed::Cast
                && ResolveSpeed(11, L2) == Speed::Ritual && ResolveSpeed(15, L2) == Speed::Ritual
                && ResolveSpeed(16, L2) == Speed::None;
        sp = sp && ResolveSpeed(5, L2, true) == Speed::Ritual;   // explicit ritual request honoured
        Limits L3 = MakeLimits(400.0);
        sp = sp && ResolveSpeed(6, L3) == Speed::Impulse && ResolveSpeed(12, L3) == Speed::Cast
                && ResolveSpeed(13, L3) == Speed::Ritual;
        check(sp, "T03b", "ResolveSpeed boundary lengths per tier");
    }

    // ---------------- T04 resonance growth and Void price ----------------
    {
        FieldState S; double res = kResonanceBase;
        CastResult r = ApplyChain(S, CH({RI("Fehu"), RI("Isa"), RI("Raido")}), res);
        bool ok = r.accepted && r.speed == Speed::Impulse && near(r.voidCost, 0.03, 1e-12, 1e-12)
                  && near(res, 13.0, 1e-12, 1e-12) && near(S.ch[Ch_void], 0.03, 1e-9, 1e-9);
        FieldState S2; double res2 = 200.0;
        CastResult r2 = ApplyChain(S2, std::vector<RuneInstance>(10, RI("Fehu")), res2);
        ok = ok && r2.accepted && r2.speed == Speed::Cast && near(r2.voidCost, 0.2, 1e-12, 1e-12)
             && near(res2, 210.0, 1e-12, 1e-12);
        FieldState S3; double res3 = 200.0;
        CastResult r3 = ApplyChain(S3, std::vector<RuneInstance>(11, RI("Fehu")), res3);
        ok = ok && r3.accepted && r3.speed == Speed::Ritual && near(r3.voidCost, 0.55, 1e-12, 1e-12);
        // resonance never decreases on any accepted cast (CANON section 7)
        ok = ok && near(res3, 211.0, 0, 1e-12) && res3 > res2 && res2 > res;
        FieldState S4; double res4 = 399.0;
        ApplyChain(S4, std::vector<RuneInstance>(12, RI("Uruz")), res4);
        ok = ok && near(res4, 411.0, 0, 1e-12);
        check(ok, "T04", "Void price per speed (0.01/0.02/0.05) and resonance +1 per rune, never decreases");
    }

    // ---------------- T05 clamps and extreme magnitudes ----------------
    {
        FieldState S; double res = 1000.0;
        // cooling past absolute zero
        ApplyChain(S, CH({RI("Isa", 10.0), RI("Isa", 10.0), RI("Isa", 10.0)}), res);
        bool ok = near(S.ch[Ch_temperature], 0.0, 0, 1e-12);
        // entropy saturation
        FieldState S2; double res2 = 1000.0;
        ApplyChain(S2, CH({RI("Balance", 10.0), RI("Chaos", 10.0), RI("Hagalaz", 10.0)}), res2);
        ok = ok && near(S2.ch[Ch_entropy], 1.0, 0, 1e-12);
        // charge clamp
        FieldState S3; double res3 = 1000.0;
        ApplyChain(S3, std::vector<RuneInstance>(6, RI("Spark", 10.0)), res3);
        ok = ok && near(S3.ch[Ch_charge], kChargeMax, 0, 1e-12);
        // below the cap the value is exactly linear (1 x Spark mag 1 -> +25)
        FieldState S3b; double res3b = 10.0;
        ApplyChain(S3b, CH({RI("Spark")}), res3b);
        ok = ok && near(S3b.ch[Ch_charge], 25.0, 0, 1e-12);
        // void clamp at 1000
        FieldState S4; double res4 = 1000.0; S4.ch[Ch_void] = 999.9;
        ApplyChain(S4, std::vector<RuneInstance>(15, RI("Wyrd")), res4);
        ok = ok && near(S4.ch[Ch_void], kVoidMax, 0, 1e-12);
        // velocity cap 30 m/s per cast
        FieldState S5; double res5 = 1000.0;
        ApplyChain(S5, CH({RI("Claw", 10.0), RI("Claw", 10.0)}), res5);
        ok = ok && near(S5.speed(), kMaxVelocityDelta, 1e-9, 1e-9);
        // gravity delta cap 30 m/s^2 per cast
        FieldState S6; double res6 = 1000.0;
        ApplyChain(S6, CH({RI("Gebo", 10.0), RI("Gebo", 10.0)}), res6);
        ok = ok && near(S6.ch[Ch_gravity_z], -kStdGravity + kMaxGravityDelta, 1e-9, 1e-9);
        // time rate clamp [0,2]
        FieldState S7; double res7 = 1000.0;
        ApplyChain(S7, CH({RI("Chronos", 10.0), RI("Chronos", 10.0)}), res7);
        ok = ok && near(S7.ch[Ch_time_rate], kTimeRateMax, 0, 1e-12);
        FieldState S8; double res8 = 1000.0;
        ApplyChain(S8, CH({RI("Kairos", 10.0), RI("Kairos", 10.0)}), res8);
        ok = ok && near(S8.ch[Ch_time_rate], kTimeRateMin, 0, 1e-12);
        ok = ok && S.finite() && S2.finite() && S3.finite() && S4.finite() && S5.finite() && S6.finite();
        check(ok, "T05", "clamps: T>=0, entropy<=1, charge +-1000, void<=1000, v<=30 m/s, g cap 30 m/s^2, TimeRate 0..2");
    }

    // ---------------- T06 time-rate pair clock ----------------
    {
        double clk = PairClock(0.5, 0.25);
        bool ok = near(clk, 0.25, 0, 1e-15) && near(PairClock(0.0, 1.0), 0.0, 0, 1e-15)
                  && near(PairClock(2.0, 2.0), 2.0, 0, 1e-15);
        // frozen process: dt * clock == 0
        ok = ok && near(kFixedStepSeconds * PairClock(0.0, 1.5), 0.0, 0, 1e-15);
        ok = ok && near(SafeDivideByTimeRate(1.0, 0.0), 1.0 / kTimeRateGuard, 1e-12, 1e-12);
        ok = ok && near(SafeDivideByTimeRate(1.0, 0.5), 2.0, 1e-12, 1e-12);
        check(ok, "T06", "pair clock = min(TimeRate); zero freezes; division guard 1e-4");
    }

    // ---------------- T07 commutativity across all 1936 ordered pairs ----------------
    {
        int sameModel = 0, diffModel = 0, sameClampEach = 0, diffClampEach = 0;
        int sameUnclamped = 0;
        std::ofstream csv(outDir + "/pair-states-cpp.csv");
        csv << "A,B,T,L,E,Life,Death,Charge,Mem,Void,Time,GravZ,Space,Resist,Vx,Vy,Vz\n";
        for (int a = 0; a < 44; ++a) for (int b = 0; b < 44; ++b) {
            FieldState sab; double r1 = kResonanceBase;
            CastResult rab = ApplyChain(sab, CH({RuneInstance{a, 1.0}, RuneInstance{b, 1.0}}), r1);
            FieldState sba; double r2 = kResonanceBase;
            CastResult rba = ApplyChain(sba, CH({RuneInstance{b, 1.0}, RuneInstance{a, 1.0}}), r2);
            bool eq = true;
            for (int c = 0; c < NC; ++c) eq = eq && near(sab.ch[c], sba.ch[c], 0, 1e-9);
            eq = eq && near(sab.speed(), sba.speed(), 0, 1e-9) && rab.accepted == rba.accepted;
            (eq ? sameModel : diffModel)++;
            csv << rune_canon::kTable[a].registry_name << "," << rune_canon::kTable[b].registry_name;
            csv << "," << sab.ch[Ch_temperature] << "," << sab.ch[Ch_light_flux] << "," << sab.ch[Ch_entropy]
                << "," << sab.ch[Ch_life_force] << "," << sab.ch[Ch_death_force] << "," << sab.ch[Ch_charge]
                << "," << sab.ch[Ch_memory] << "," << sab.ch[Ch_void] << "," << sab.ch[Ch_time_rate]
                << "," << sab.ch[Ch_gravity_z] << "," << sab.ch[Ch_space_distortion]
                << "," << sab.ch[Ch_resistance] << "," << sab.vx << "," << sab.vy << "," << sab.vz << "\n";
            // clamp-each variant
            FieldState x1; double q1 = kResonanceBase;
            ApplyChain(x1, CH({RuneInstance{a, 1.0}, RuneInstance{b, 1.0}}), q1, false, 1, 0, 0, true);
            FieldState x2; double q2 = kResonanceBase;
            ApplyChain(x2, CH({RuneInstance{b, 1.0}, RuneInstance{a, 1.0}}), q2, false, 1, 0, 0, true);
            bool eq2 = true;
            for (int c = 0; c < NC; ++c) eq2 = eq2 && near(x1.ch[c], x2.ch[c], 0, 1e-9);
            eq2 = eq2 && near(x1.speed(), x2.speed(), 0, 1e-9);
            (eq2 ? sameClampEach : diffClampEach)++;
            // unclamped interior sum (analytic)
            auto d1 = ChannelDeltas({RuneInstance{a, 1.0}, RuneInstance{b, 1.0}});
            auto d2 = ChannelDeltas({RuneInstance{b, 1.0}, RuneInstance{a, 1.0}});
            bool eq3 = true;
            for (int c = 0; c < NC; ++c) eq3 = eq3 && near(d1[c], d2[c], 0, 1e-12);
            if (eq3) ++sameUnclamped;
        }
        csv.close();
        std::cout << "INFO T07 model_equal=" << sameModel << " model_diff=" << diffModel
                  << " clampEach_equal=" << sameClampEach << " clampEach_diff=" << diffClampEach
                  << " unclamped_equal=" << sameUnclamped << "\n";
        check(diffModel == 0 && sameModel == 1936 && sameUnclamped == 1936,
              "T07a", "canon additive model: all 1936 ordered pairs commute (exact to 1e-9)");
        std::cout << "INFO T07b pair-level clamp-each differences=" << diffClampEach
                  << " (only same-sign saturation is reachable at magnitude 1)\n";
        check(diffClampEach == 0, "T07b",
              "pair level, magnitude 1: every bound hit is same-sign, so order still commutes (0 differences)");
        // synthetic opposing-sign saturation (lossy clamp) is order-dependent
        FieldState p1; double rp1 = 1000.0;
        ApplyChain(p1, CH({RI("Balance", 2.0), RI("Synthesis", 4.0)}), rp1, false, 1, 0, 0, true);
        FieldState p2; double rp2 = 1000.0;
        ApplyChain(p2, CH({RI("Synthesis", 4.0), RI("Balance", 2.0)}), rp2, false, 1, 0, 0, true);
        std::cout << "INFO T07c entropy Balance2->Synthesis4=" << p1.ch[Ch_entropy]
                  << " Synthesis4->Balance2=" << p2.ch[Ch_entropy] << "\n";
        check(std::fabs(p1.ch[Ch_entropy] - p2.ch[Ch_entropy]) > 1e-6, "T07c",
              "lossy saturation (clamp discards overshoot) makes order observable");
    }

    // ---------------- T08 saturation order-dependence examples ----------------
    {
        FieldState a; a.ch[Ch_temperature] = 20.0; double ra = 1000.0;
        ApplyChain(a, CH({RI("Isa"), RI("Isa"), RI("Isa")}), ra, false, 1, 0, 0, true);
        double afterIsa = a.ch[Ch_temperature];
        ApplyChain(a, CH({RI("Fehu")}), ra, false, 1, 0, 0, true);
        FieldState b; b.ch[Ch_temperature] = 20.0; double rb = 1000.0;
        ApplyChain(b, CH({RI("Fehu")}), rb, false, 1, 0, 0, true);
        ApplyChain(b, CH({RI("Isa"), RI("Isa"), RI("Isa")}), rb, false, 1, 0, 0, true);
        bool differs = std::fabs(a.ch[Ch_temperature] - b.ch[Ch_temperature]) > 1.0;
        // interior (no clamp) cancellation is exact
        FieldState c; double rc = 1000.0;
        ApplyChain(c, CH({RI("Fehu"), RI("Isa")}), rc);
        bool cancel = near(c.ch[Ch_temperature], 293.15, 0, 1e-9);
        std::cout << "INFO T08 clampEach IsaIsaIsa->Fehu=" << a.ch[Ch_temperature]
                  << " Fehu->IsaIsaIsa=" << b.ch[Ch_temperature] << " afterIsa=" << afterIsa << "\n";
        check(differs && cancel, "T08", "saturating order differs; interior Fehu+Isa cancels exactly");
    }

    // ---------------- T09 triples: full ordered distinct triples ----------------
    {
        long long total = 0, additiveOk = 0, clampEachDiff = 0;
        for (int a = 0; a < 44; ++a) for (int b = 0; b < 44; ++b) for (int c = 0; c < 44; ++c) {
            if (a == b || b == c || a == c) continue;
            ++total;
            auto d = ChannelDeltas({RuneInstance{a, 1.0}, RuneInstance{b, 1.0}, RuneInstance{c, 1.0}});
            FieldState S; double r = kResonanceBase;
            ApplyChain(S, CH({RuneInstance{a, 1.0}, RuneInstance{b, 1.0}, RuneInstance{c, 1.0}}), r);
            bool ok = near(S.ch[Ch_entropy], std::min(1.0, std::max(0.0, 0.5 + d[Ch_entropy])), 0, 1e-9)
                   && near(S.ch[Ch_temperature], std::max(0.0, 293.15 + d[Ch_temperature]), 0, 1e-6)
                   && near(S.ch[Ch_memory], std::min(1.0, std::max(0.0, d[Ch_memory])), 0, 1e-9)
                   && S.finite();
            if (ok) ++additiveOk;
            FieldState P; double rp = kResonanceBase;
            ApplyChain(P, CH({RuneInstance{a, 1.0}, RuneInstance{b, 1.0}, RuneInstance{c, 1.0}}), rp, false, 1, 0, 0, true);
            FieldState Q; double rq = kResonanceBase;
            ApplyChain(Q, CH({RuneInstance{c, 1.0}, RuneInstance{b, 1.0}, RuneInstance{a, 1.0}}), rq, false, 1, 0, 0, true);
            bool same = true;
            for (int k = 0; k < NC; ++k) same = same && near(P.ch[k], Q.ch[k], 0, 1e-9);
            if (!same) ++clampEachDiff;
        }
        std::cout << "INFO T09 triples_total=" << total << " additive_matches=" << additiveOk
                  << " clampEach_order_diff=" << clampEachDiff << "\n";
        check(total == 79464LL && additiveOk == total, "T09a",
              "all 79,464 ordered distinct triples match additive+clamp prediction, finite");
        check(clampEachDiff > 0, "T09b", "triples: clamp-per-rune order sensitivity detected");
    }

    // ---------------- T10 repeat accounting ----------------
    {
        FieldState a; double ra = 1000.0;
        ApplyChain(a, CH({RI("Fehu"), RI("Fehu")}), ra);
        FieldState b; double rb = 1000.0;
        ApplyChain(b, CH({RI("Fehu")}), rb);
        ApplyChain(b, CH({RI("Fehu")}), rb);
        bool ok = near(a.ch[Ch_temperature], b.ch[Ch_temperature], 0, 1e-9)
                  && near(a.ch[Ch_light_flux], b.ch[Ch_light_flux], 0, 1e-9);
        // attenuation hook: 0.5 per repeat occurrence
        FieldState c; double rc = 1000.0;
        ApplyChain(c, CH({RI("Fehu"), RI("Fehu")}), rc, false, 1, 0, 0, false, 0.5);
        double expected = 293.15 + 100.0 + 100.0 * 0.5;
        ok = ok && near(c.ch[Ch_temperature], expected, 0, 1e-9);
        std::cout << "INFO T10 repeat_neutral_T=" << a.ch[Ch_temperature]
                  << " atten0.5_T=" << c.ch[Ch_temperature] << " expected=" << expected << "\n";
        check(ok, "T10", "repeat: default canon-neutral doubling; attenuation hook (PROPOSED-BALANCE) applies");
    }

    // ---------------- T11 resource depletion: void price decay ----------------
    {
        double v = 0.0;
        for (int i = 0; i < 400; ++i) v = StepVoidPrice(v, kVoidGainPerCast, 1.0);
        double analytic = kVoidGainPerCast * std::exp(-1.0 / kVoidDecayTau) / (1.0 - std::exp(-1.0 / kVoidDecayTau));
        bool ok = near(v, analytic, 1e-9, 1e-9) && v > 1.8 && v < 2.0;
        // floor at zero (no negative void) and hard cap
        double v0 = StepVoidPrice(0.0, 0.0, 1.0);
        ok = ok && v0 == 0.0 && StepVoidPrice(kVoidMax, 5.0, 1.0) <= kVoidMax;
        std::cout << "INFO T11 void_eq=" << v << " analytic=" << analytic << "\n";
        check(ok, "T11", "void price equilibrium ~1.902 at 1 cast/s (tau=10 s), non-negative");
    }

    // ---------------- T12 energy ledger (SI, granite anchor) ----------------
    {
        double q1 = SensibleHeatJ(1.0, 100.0);
        double q2 = SensibleHeatJ(1.0, -100.0);
        bool ok = near(q1, 2700.0 * 769.0 * 100.0, 1e-12, 1e-6) && near(q1 + q2, 0.0, 0, 1e-6);
        // magnitude scaling: 2 castings of Fehu mag=1 equals mag=2 delta
        FieldState a; double ra = 1000.0;
        ApplyChain(a, CH({RI("Fehu", 2.0)}), ra);
        double dT = a.ch[Ch_temperature] - 293.15;
        double q3 = SensibleHeatJ(1.0, dT);
        ok = ok && near(q3, 2.0 * q1, 1e-12, 1e-6);
        std::cout << "INFO T12 Q(Fehu mag1, 1 m3 granite, +100 K)=" << q1
                  << " J ; mag2=" << q3 << " J\n";
        check(ok, "T12", "sensible-heat ledger: 207.63 MJ for +100 K on 1 m3 granite; linear in magnitude");
    }

    // ---------------- T13 gravity anomaly status window ----------------
    {
        FieldState S; double r = 1000.0;
        ApplyChain(S, CH({RI("Gebo")}), r);
        double dg = S.ch[Ch_gravity_z] - (-kStdGravity);
        // free-fall displacement in the 3 s status window: 0.5*|g|*t^2
        double disp = 0.5 * std::fabs(-kStdGravity + dg) * kGravityStatusSeconds * kGravityStatusSeconds;
        bool ok = near(dg, 5.0, 0, 1e-9) && S.finite()
                  && near(disp, 0.5 * 4.81 * 3.0 * 3.0, 1e-12, 1e-9);
        std::cout << "INFO T13 dg=" << dg << " m/s^2 freefall_3s_disp=" << disp << " m\n";
        check(ok, "T13", "gravity delta +5 m/s^2 within cap; 3 s status window displacement finite");
    }

    // ---------------- T14 zero time rate freezes process ----------------
    {
        FieldState S; double r = 1000.0;
        ApplyChain(S, CH({RI("Kairos")}), r);
        double rate = S.ch[Ch_time_rate];
        bool ok = near(rate, 0.75, 0, 1e-12) && near(PairClock(rate, 1.0), 0.75, 0, 1e-12);
        FieldState S2; double r2 = 1000.0;
        ApplyChain(S2, CH({RI("Kairos", 4.0)}), r2);
        ok = ok && near(S2.ch[Ch_time_rate], 0.0, 0, 1e-12)
             && near(kFixedStepSeconds * PairClock(S2.ch[Ch_time_rate], 1.0), 0.0, 0, 1e-15);
        std::cout << "INFO T14 time_rate(Kairos1)=" << rate << " time_rate(Kairos4)=" << S2.ch[Ch_time_rate] << "\n";
        check(ok, "T14", "Kairos -0.25 -> 0.75; magnitude 4 reachable true zero freezes process");
    }

    // ---------------- T15 rejection paths ----------------
    {
        FieldState S; double res15 = 10.0;
        CastResult c1 = ApplyChain(S, std::vector<RuneInstance>(), res15);
        CastResult c2 = ApplyChain(S, std::vector<RuneInstance>(4, RI("Fehu")), res15);   // R=10 tier: impulse max 3
        CastResult c3 = ApplyChain(S, CH({RuneInstance{0, std::nan("")}}), res15);
        CastResult c4 = ApplyChain(S, std::vector<RuneInstance>(16, RI("Fehu")), res15);
        bool ok = !c1.accepted && !c2.accepted && !c3.accepted && !c4.accepted
                  && !c1.reject.empty() && c1.resonanceBefore == c1.resonanceAfter
                  && near(res15, 10.0, 0, 1e-12);
        check(ok, "T15", "rejections: empty, over-tier length, NaN magnitude, 16 runes; resonance untouched");
    }

    // ---------------- T16 deterministic random chains, fixed seed ----------------
    {
        auto runSuite = [&]() {
            std::mt19937_64 rng(0x08A5EEDULL);
            std::uniform_int_distribution<int> idDist(0, 43);
            std::uniform_real_distribution<double> magDist(0.1, 10.0);
            std::uniform_real_distribution<double> dirDist(-1.0, 1.0);
            uint64_t hash = 1469598103934665603ULL;
            FieldState S; double res = 1000.0;
            bool allFinite = true; int accepted = 0;
            for (int i = 0; i < 1000; ++i) {
                int len = 1 + static_cast<int>(rng() % 15);
                std::vector<RuneInstance> chain;
                for (int k = 0; k < len; ++k) chain.push_back(RuneInstance{idDist(rng), magDist(rng)});
                double dx = dirDist(rng), dy = dirDist(rng), dz = dirDist(rng);
                double n = std::sqrt(dx*dx + dy*dy + dz*dz);
                if (n < 1e-9) { dx = 1.0; dy = dz = 0.0; n = 1.0; }
                dx /= n; dy /= n; dz /= n;
                CastResult r = ApplyChain(S, chain, res, false, dx, dy, dz);
                if (r.accepted) ++accepted;
                allFinite = allFinite && S.finite();
                for (int c = 0; c < NC; ++c) {
                    uint64_t bits; std::memcpy(&bits, &S.ch[c], sizeof(bits));
                    hash ^= bits; hash *= 1099511628211ULL;
                }
            }
            return std::tuple<uint64_t,int,bool>(hash, accepted, allFinite);
        };
        auto [h1, a1, f1] = runSuite();
        auto [h2, a2, f2] = runSuite();
        std::cout << "INFO T16 seed=0x08A5EED hash=" << h1 << " accepted=" << a1 << " finite=" << f1 << "\n";
        check(h1 == h2 && a1 == a2 && f1 && f2 && a1 == 1000, "T16",
              "1000 random chains, fixed seed 0x08A5EED: identical hash, all accepted, all finite");
    }

    // ---------------- T17 pair channel bookkeeping vs clamp(base + delta) ----------------
    {
        int saturated = 0, exact = 0; bool ok = true;
        int satVel = 0, satEntropy = 0, satLife = 0, satDeath = 0;
        for (int a = 0; a < 44; ++a) for (int b = 0; b < 44; ++b) {
            FieldState S; double r = kResonanceBase;
            ApplyChain(S, CH({RuneInstance{a, 1.0}, RuneInstance{b, 1.0}}), r);
            auto d = ChannelDeltas({RuneInstance{a, 1.0}, RuneInstance{b, 1.0}});
            FieldState E;  // expected = clamp(base + delta) with the same caps
            for (int c = 0; c < NC; ++c) E.ch[c] = 0.0;
            for (int c = 0; c < NC; ++c) E.ch[c] += d[c];
            E.ch[Ch_velocity] = 0.0;  // velocity delta lives in the vector (E.vx below), not in the scalar slot
            E.ch[Ch_temperature] += 293.15; E.ch[Ch_entropy] += 0.5;
            E.ch[Ch_life_force] += 0.5; E.ch[Ch_death_force] += 0.5;
            E.ch[Ch_gravity_z] += -kStdGravity; E.ch[Ch_time_rate] += 1.0;
            double dv = d[Ch_velocity];
            if (std::fabs(dv) > kMaxVelocityDelta) dv = (dv > 0 ? kMaxVelocityDelta : -kMaxVelocityDelta);
            double dg = d[Ch_gravity_z];
            if (std::fabs(dg) > kMaxGravityDelta) dg = (dg > 0 ? kMaxGravityDelta : -kMaxGravityDelta);
            E.ch[Ch_gravity_z] = -kStdGravity + dg;
            E.vx = dv;
            E.ch[Ch_void] += VoidPerRune(Speed::Impulse) * 2.0;  // chain of 2 at R=10 -> Impulse
            E.clamp();
            bool same = true;
            for (int c = 0; c < NC; ++c) same = same && near(S.ch[c], E.ch[c], 0, 1e-9);
            same = same && near(S.vx, E.vx, 0, 1e-9);
            if (same) ++exact;
            bool hit = false;
            if (std::fabs(d[Ch_velocity]) > kMaxVelocityDelta) { hit = true; ++satVel; }
            if (0.5 + d[Ch_entropy] > 1.0) { hit = true; ++satEntropy; }
            if (0.5 + d[Ch_life_force] > 1.0) { hit = true; ++satLife; }
            if (0.5 + d[Ch_death_force] > 1.0) { hit = true; ++satDeath; }
            if (hit) ++saturated;
        }
        std::cout << "INFO T17 exact_vs_clamp=" << exact << " of 1936; saturated_pairs=" << saturated
                  << " (vel=" << satVel << " entropy=" << satEntropy << " life=" << satLife
                  << " death=" << satDeath << ")\n";
        check(ok && exact == 1936 && saturated == 64, "T17",
              "all 1936 pairs equal clamp(base+delta) with caps; 64 pairs hit a bound at magnitude 1");
    }

    // ---------------- T18 reverse-sign chain restores interior state ----------------
    {
        FieldState S; double r = 1000.0;
        ApplyChain(S, CH({RI("Fehu"), RI("Uruz"), RI("Ansuz")}), r);
        ApplyChain(S, CH({RI("Fehu", -1.0)}), r);   // negative magnitude is invalid -> must reject
        bool rejectedNegative = near(S.ch[Ch_temperature], 293.15 + 100.0, 0, 1e-9);
        // emulate inverse with Isa (temperature opposite) on interior state
        FieldState S2; double r2 = 1000.0;
        ApplyChain(S2, CH({RI("Fehu")}), r2);
        ApplyChain(S2, CH({RI("Isa")}), r2);
        bool ok = rejectedNegative && near(S2.ch[Ch_temperature], 293.15, 0, 1e-9)
                  && near(S2.ch[Ch_light_flux], 50.0, 0, 1e-9);
        check(ok, "T18", "negative magnitude rejected; Fehu then Isa restores interior temperature exactly");
    }

    // ---------------- T19 max stress: 15 runes, magnitude 10 ----------------
    {
        std::vector<RuneInstance> big;
        for (int i = 0; i < 15; ++i) big.push_back(RuneInstance{(i * 3) % 44, 10.0});
        FieldState S; double r = 400.0;
        CastResult res = ApplyChain(S, big, r, true);
        bool ok = res.accepted && res.speed == Speed::Ritual && S.finite()
                  && S.ch[Ch_temperature] >= 0.0 && S.ch[Ch_void] <= kVoidMax
                  && S.ch[Ch_time_rate] >= 0.0 && S.ch[Ch_time_rate] <= 2.0
                  && near(r, 400.0 + 15.0, 0, 1e-12);
        check(ok, "T19", "15-rune magnitude-10 ritual at R=400: accepted, finite, all clamps hold");
    }

    // ---------------- T20 canonical alias mapping ----------------
    {
        bool ok = FindRune("Raidho") == FindRune("Raido")
               && FindRune("Wyrd") == FindRune("Wird")
               && FindRune("Anaerobic") == FindRune("Anaerob")
               && FindRune("Entropia") == FindRune("Entropy")
               && FindRune("Berkana") == FindRune("Berkano");
        for (int i = 0; i < 44; ++i) ok = ok && FindRune(rune_canon::kTable[i].canon_name) == i
                                          && FindRune(rune_canon::kTable[i].registry_name) == i;
        check(ok, "T20", "5 alias pairs map to one rune id; all 44 canon and registry names resolve");
    }

    // ---------------- T21 canon constants literal guard ----------------
    {
        bool ok = kResonanceBase == 10.0 && kResonancePerRune == 1.0 && kAbsoluteMaxChain == 15
               && kCastUnlockResonance == 100.0 && kRitualUnlockResonance == 200.0
               && kLongChainResonance == 400.0
               && kImpulseVoidPerRune == 0.01 && kCastVoidPerRune == 0.02 && kRitualVoidPerRune == 0.05
               && kMagMin == 0.1 && kMagMax == 10.0
               && kTimeRateMin == 0.0 && kTimeRateMax == 2.0 && kTimeRateGuard == 1e-4
               && kVoidMax == 1000.0 && kChargeMax == 1000.0 && kStdGravity == 9.81
               && kMaxVelocityDelta == 30.0 && kMaxGravityDelta == 30.0 && kGravityStatusSeconds == 3.0
               && kVoidGainPerCast == 0.2 && kVoidOverloadSurcharge == 0.3 && kVoidDecayTau == 10.0
               && kRepeatAttenuationDefault == 1.0 && kStoneRho == 2700.0 && kStoneCp == 769.0;
        check(ok, "T21", "canon constants equal literals (resonance/thresholds/void/magnitude/caps/gravity window)");
    }

    std::cout << "== SUMMARY pass=" << g_pass << " fail=" << g_fail << " ==\n";
    return g_fail == 0 ? 0 : 1;
}
