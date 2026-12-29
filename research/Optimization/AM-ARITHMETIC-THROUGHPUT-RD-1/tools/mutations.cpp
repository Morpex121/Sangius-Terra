// AM-ARITHMETIC-THROUGHPUT-RD-1: real fault-injection probes for mutation tests.
// Each mutation is executed on a real arithmetic/computation path; the test suite
// (tests/test_mutations.py) compares against independent oracles and must detect it.
#include "bench_common.hpp"
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
using namespace aatrd;

static void fnum(double x) { if (!std::isfinite(x)) std::printf("null"); else std::printf("%.17g", x); }

#ifndef MUT_NO_SINK
static volatile uint64_t guard_sink = 0;
static uint64_t work_loop(int n) {
    float x = 1.0f;
    for (int i = 0; i < n; ++i) x = x * 1.0000001f + 0.0000001f;
    uint32_t b; std::memcpy(&b, &x, 4);
    return uint64_t(b) * 0x9e3779b97f4a7c15ULL;
}
#endif

int main(int argc, char** argv) {
    (void)argc; (void)argv;
#ifdef MUT_NO_SINK
    auto t0 = std::chrono::steady_clock::now();
    float x = 1.0f;
    for (int i = 0; i < 20000000; ++i) x = x * 1.0000001f + 0.0000001f; // result unused -> DCE
    auto t1 = std::chrono::steady_clock::now();
    double ns = std::chrono::duration<double, std::nano>(t1 - t0).count();
    std::printf("{\"dce\":true,\"checksum\":0,\"elapsed_ns\":%.6g}\n", ns);
    return 0;
#else
    FILE* f = stdout;
    std::printf("{\n\"mutations\":{\n");
    // 1. overflow / silent wrap: product of five 5-digit numbers in uint64 wraps
    {
        uint64_t m[5] = {12345, 67891, 23456, 78912, 34567};
        uint64_t wrap = 18446744073709551615ULL; // overwritten below
        uint64_t p = m[0];
        for (int i = 1; i < 5; ++i) p *= m[i]; // modular unsigned wrap, no UB
        wrap = p;
        std::printf("\"overflow_silent_wrap\":{\"inputs\":[12345,67891,23456,78912,34567],\"wrapped_hex\":\"%016llx\"},\n", (unsigned long long)wrap);
    }
    // 2. dropped rescale: normalized fixed chain with/without /10000 rescale
    {
        int64_t m[5] = {12345, 67891, 23456, 78912, 34567};
        int64_t y = 1000; // Q=1000 -> 1.0
        int64_t yMut = 1000;
        for (int i = 0; i < 5; ++i) {
            y = (y * m[i] + 5000) / 10000;
            // mutation: missing scale normalization; stop before overflow by wrapping? use int64 saturated style only on first step
            if (i == 0) yMut = yMut * m[i]; // missing /10000
        }
        std::printf("\"dropped_rescale\":{\"clean_end\":%lld,\"mutated_end\":%lld},\n", (long long)y, (long long)yMut);
    }
    // 3. lost remainder: 1,000,000 additions of 1e-6 to 1.0 in FP32 vs FP64 residual accumulator
    {
        float s = 1.0f;
        for (int i = 0; i < 1000000; ++i) s = s + 1e-6f;
        double residHi = 1.0; double resid = 0.0;
        for (int i = 0; i < 1000000; ++i) {
            double want = residHi + resid + 1e-6;
            residHi = double(float(want));
            resid = want - residHi;
        }
        std::printf("\"lost_remainder\":{\"fp32_naive\":"); fnum(double(s));
        std::printf(",\"fp32_residual\":"); fnum(residHi + resid); std::printf(",\"exact\":2.0},\n");
    }
    // 4. optimized-away benchmark probe (guarded vs unguarded compiled separately)
    {
        auto t0 = std::chrono::steady_clock::now();
        uint64_t chk = work_loop(20000000);
        guard_sink ^= chk;
        auto t1 = std::chrono::steady_clock::now();
        double ns = std::chrono::duration<double, std::nano>(t1 - t0).count();
        std::printf("\"optimized_away_benchmark\":{\"guarded_checksum\":%llu,\"guarded_elapsed_ns\":%.6g},\n", (unsigned long long)chk, ns);
    }
    // 5. wrong unit cm vs m: free fall 1 s from rest: correct 4.905 m vs 490.5 (if g=981 treated as m/s^2)
    {
        double correct = 0.5 * 9.81 * 1.0 * 1.0;
        double wrong = 0.5 * 981.0 * 1.0 * 1.0;
        std::printf("\"wrong_unit_cm_m\":{\"correct_m\":%.12g,\"mutated_m\":%.12g},\n", correct, wrong);
    }
    // 6. wrong FMA / rounding: fixed truncation vs round-to-nearest and fma vs split mul-add
    {
        int64_t y = 1000, yTrunc = 1000;
        int64_t m[5] = {12345, 67891, 23456, 78912, 34567};
        for (int i = 0; i < 5; ++i) {
            y = (y * m[i] + 5000) / 10000;
            yTrunc = (yTrunc * m[i]) / 10000; // truncation toward zero, no +5000
        }
        float a = 1.0f + 1.0f / 4096.0f, b = 1.0f + 1.0f / 4096.0f, c = -1.0f;
        float withFma = std::fma(a, b, c);
        float split = float(float(a * b) + c);
        std::printf("\"wrong_fma_rounding\":{\"round_nearest_end\":%lld,\"truncated_end\":%lld,\"fma_result\":%.9g,\"split_result\":%.9g,\"fma_diff\":%.9g},\n",
            (long long)y, (long long)yTrunc, double(withFma), double(split), double(withFma - split));
    }
    // 7. gravity wrong sign / missing distance power / lost small contribution / r2 overflow / broken pair symmetry
    {
        // wrong sign: central accel at r=10, mu=500 -> -5 m/s^2 vs +5
        double r = 10.0, mu = 500.0;
        double accCorrect = -mu / (r * r);
        double accWrongSign = +mu / (r * r);
        std::printf("\"gravity_wrong_sign\":{\"correct\":%.12g,\"mutated\":%.12g},\n", accCorrect, accWrongSign);
        // missing distance power: correct -mu/r^2 vs -mu/r^3
        double accClassic = -mu / (r * r);
        double accMut = -mu / (r * r * r);
        std::printf("\"gravity_missing_distance_power\":{\"correct\":%.12g,\"mutated\":%.12g,\"r\":%g,\"mu\":%g},\n", accClassic, accMut, r, mu);
        // lost small contribution: two sources at body; big mu=1e12 at r=1 (x dir) + small mu=1e3 at r=1 (y dir)
        double big = 1e12, small = 1e3;
        float fx = float(big), fy = float(small);
        float naive = fx + fy; // FP32: 1e12 ulp ~65536, small 1e3 lost entirely
        double comp = double(big) + double(small);
        double ksum = big + (small - (big - big)); // Kahan-like compensation
        std::printf("\"gravity_lost_small_contribution\":{\"big\":%.17g,\"small\":%.17g,\"fp32_naive\":%.17g,\"fp64\":%.17g,\"kahan\":%.17g},\n", big, small, double(naive), comp, ksum);
        // r2 overflow int32 Q12 fixed: x=100000 m -> Q12 = 409600000, square overflows int32
        int32_t qx = int32_t(100000.0 * 4096.0);
        int64_t exactSq = int64_t(qx) * int64_t(qx);
        int32_t wrapped = int32_t(exactSq); // implementation-defined wrap on 2's complement -> mutation
        int overflow = (exactSq > 2147483647LL || exactSq < -2147483648LL) ? 1 : 0;
        std::printf("\"gravity_r2_overflow\":{\"qx\":%d,\"exact_r2_q24\":%lld,\"wrapped_i32\":%d,\"overflow\":%d},\n",
            int(qx), (long long)exactSq, int(wrapped), overflow);
        // broken pair symmetry: equal masses 1e18, r=100, force on i vs j
        double G = 6.67430e-11, m = 1e18, dist = 100.0;
        double f = G * m * m / (dist * dist);
        double fi = f, fj = -f;
        double pBefore = 0.0; // opposite momenta cancel
        double pAfterBroken = fi * 1.0; // only fi applied in broken mutation
        double pAfterClean = fi + fj;
        std::printf("\"gravity_broken_pair_symmetry\":{\"clean_pair_sum\":%.17g,\"broken_pair_sum\":%.17g},\n", pAfterClean, pAfterBroken);
    }
    std::printf("\"__end__\":null}\n}\n");
    return 0;
#endif
}
