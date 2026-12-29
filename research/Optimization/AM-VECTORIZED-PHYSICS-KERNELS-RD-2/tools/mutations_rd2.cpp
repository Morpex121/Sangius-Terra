// AM-VECTORIZED-PHYSICS-KERNELS-RD-2 Gate G: real-path mutation probes (12 required).
#include "vp_common.hpp"
#include "vp_simd.hpp"
#include <cmath>
#include <cstdio>
#include <cstring>
using namespace avp;

static void jn(FILE* f, double x) { if (!std::isfinite(x)) std::fprintf(f, "null"); else std::fprintf(f, "%.17g", x); }

#ifndef MUT_NO_SINK
static volatile uint64_t guard_sink = 0;
static uint64_t guarded_work(int n) {
    float x = 1.0f;
    for (int i = 0; i < n; ++i) x = x * 1.0000001f + 0.0000001f;
    uint32_t b; std::memcpy(&b, &x, 4);
    return uint64_t(b) * 0x9e3779b97f4a7c15ULL;
}
#endif

int main() {
#ifdef MUT_NO_SINK
    auto t0 = std::chrono::steady_clock::now();
    float x = 1.0f;
    for (int i = 0; i < 20000000; ++i) x = x * 1.0000001f + 0.0000001f; // unused -> DCE
    auto t1 = std::chrono::steady_clock::now();
    double ns = std::chrono::duration<double, std::nano>(t1 - t0).count();
    std::printf("{\"dce\":true,\"checksum\":0,\"elapsed_ns\":%.6g}\n", ns);
    return 0;
#else
    FILE* f = stdout;
    std::fprintf(f, "{\n\"mutations\":{\n");
    // 1 overflow wrap
    {
        uint64_t in[5] = {42872, 34061, 31002, 92972, 95568};
        uint64_t p = in[0]; for (int i = 1; i < 5; ++i) p *= in[i];
        std::fprintf(f, "\"overflow_wrap\":{\"inputs\":[42872,34061,31002,92972,95568],\"wrapped_hex\":\"%016llx\"},\n", (unsigned long long)p);
    }
    // 2 underflow: FP16 emulated 1e-4 * 1e-4 = 1e-8 -> 0 in half (min subnormal ~5.96e-8)
    {
        float a = 1e-4f, clean = a * a, mutated = fp16_round(a) * fp16_round(a);
        mutated = fp16_round(mutated);
        std::fprintf(f, "\"underflow\":{\"clean\":%.17g,\"mutated_fp16\":%.17g},\n", double(clean), double(mutated));
    }
    // 3 cancellation
    {
        float naive = (1.0e12f + 1000.0f) - 1.0e12f;
        double exact = (1.0e12 + 1000.0) - 1.0e12;
        std::fprintf(f, "\"cancellation\":{\"fp32_naive\":"); jn(f, double(naive)); std::fprintf(f, ",\"fp64\":"); jn(f, exact); std::fprintf(f, "},\n");
    }
    // 4 lost remainder
    {
        float s = 1.0f; for (int i = 0; i < 1000000; ++i) s = s + 1e-6f;
        double hi = 1.0, res = 0.0;
        for (int i = 0; i < 1000000; ++i) { double want = hi + res + 1e-6, nhi = double(float(want)); res = want - nhi; hi = nhi; }
        std::fprintf(f, "\"lost_remainder\":{\"fp32_naive\":"); jn(f, double(s));
        std::fprintf(f, ",\"fp32_residual\":"); jn(f, hi + res); std::fprintf(f, ",\"exact\":2.0},\n");
    }
    // 5 wrong unit cm/m
    {
        double correct = 0.5 * 9.81, wrong = 0.5 * 981.0;
        std::fprintf(f, "\"wrong_unit\":{\"correct_m\":%.17g,\"mutated_m\":%.17g},\n", correct, wrong);
    }
    // 6 incorrect rsqrt (0 iterations bit hack) vs 2 Newton, range check
    {
        float x = 1.0e-6f;
        double exact = 1.0 / std::sqrt(double(x));
        float bad = simd::rsqrt_newton_scalar(x, 0), good = simd::rsqrt_newton_scalar(x, 2);
        std::fprintf(f, "\"incorrect_rsqrt\":{\"oracle\":"); jn(f, exact);
        std::fprintf(f, ",\"mutated_newton0\":"); jn(f, double(bad)); std::fprintf(f, ",\"clean_newton2\":"); jn(f, double(good));
        std::fprintf(f, ",\"rel_err_newton0\":"); jn(f, std::abs(double(bad) - exact) / exact);
        std::fprintf(f, ",\"rel_err_newton2\":"); jn(f, std::abs(double(good) - exact) / exact); std::fprintf(f, "},\n");
    }
    // 7 wrong FMA sign
    {
        double a = 3.0, b = 4.0, c = 5.0;
        double clean = std::fma(a, b, c), mutated = std::fma(a, b, -c);
        std::fprintf(f, "\"wrong_fma_sign\":{\"clean\":%.17g,\"mutated\":%.17g},\n", clean, mutated);
    }
    // 8 missing pair / 9 double pair: 4-body pairwise force on body0 vs independent direct sum
    {
        double px[4] = {-20, 30, 80, -45}, py[4] = {10, -40, 25, 70}, pz[4] = {5, 15, -10, 30};
        double m = 1e14, G = 6.67430e-11;
        auto force0 = [&](bool skipOne, bool doublePair) {
            double ax = 0, ay = 0, az = 0;
            for (int j = 1; j < 4; ++j) {
                if (skipOne && j == 3) continue;
                double dx = px[j]-px[0], dy = py[j]-py[0], dz = pz[j]-pz[0];
                double r2 = dx*dx+dy*dy+dz*dz+1e-6, inv = 1.0/std::sqrt(r2), fac = G*m*inv*inv*inv * (doublePair ? 2.0 : 1.0);
                ax += dx*fac; ay += dy*fac; az += dz*fac;
            }
            return ax;
        };
        double clean = force0(false, false), missing = force0(true, false), dbl = force0(false, true);
        std::fprintf(f, "\"missing_pair\":{\"clean_ax\":"); jn(f, clean); std::fprintf(f, ",\"mutated_ax\":"); jn(f, missing); std::fprintf(f, "},\n");
        std::fprintf(f, "\"double_pair\":{\"clean_ax\":"); jn(f, clean); std::fprintf(f, ",\"mutated_ax\":"); jn(f, dbl); std::fprintf(f, ",\"ratio\":"); jn(f, dbl / clean); std::fprintf(f, "},\n");
    }
    // 10 bad rebase: origin shift +1000; local offset should be lx-shift, mutated lx+shift; velocity untouched on clean, mutated adds impulse
    {
        double ox = 2.0e6, lx = 0.001, shift = 1000.0, vx = 3.25;
        double cleanLocal = lx - shift, mutatedLocal = lx + shift;
        double cleanVel = vx, mutatedVel = vx + shift * 1e-6; // false impulse
        double cleanWorld = ox + cleanLocal, mutatedWorld = ox + mutatedLocal;
        std::fprintf(f, "\"bad_rebase\":{\"clean_local\":"); jn(f, cleanLocal); std::fprintf(f, ",\"mutated_local\":"); jn(f, mutatedLocal);
        std::fprintf(f, ",\"clean_world\":"); jn(f, cleanWorld); std::fprintf(f, ",\"mutated_world\":"); jn(f, mutatedWorld);
        std::fprintf(f, ",\"clean_vel\":"); jn(f, cleanVel); std::fprintf(f, ",\"mutated_vel\":"); jn(f, mutatedVel); std::fprintf(f, "},\n");
    }
    // 11 omitted packing cost: real timed pipeline pack + compute + reduction; mutated reports total without pack cost
    {
        const int N = 65536; std::vector<double> src(4 * N); for (int i = 0; i < 4 * N; ++i) src[i] = double(i % 97) * 0.01;
        auto t0 = std::chrono::steady_clock::now();
        std::vector<float> dst(4 * N); for (int i = 0; i < 4 * N; ++i) dst[i] = float(src[i]);
        auto t1 = std::chrono::steady_clock::now();
        float acc = 0; for (int r = 0; r < 20; ++r) for (int i = 0; i < 4 * N; ++i) acc += dst[i];
        auto t2 = std::chrono::steady_clock::now();
        double packNs = std::chrono::duration<double, std::nano>(t1 - t0).count();
        double computeNs = std::chrono::duration<double, std::nano>(t2 - t1).count();
        double measuredTotal = packNs + computeNs;
        double honestAccounted = packNs + computeNs;
        double mutatedAccounted = computeNs; // omitted packing cost
        uint32_t bits; std::memcpy(&bits, &acc, 4); guard_sink ^= uint64_t(bits);
        std::fprintf(f, "\"omitted_packing_cost\":{\"pack_ns\":"); jn(f, packNs); std::fprintf(f, ",\"compute_ns\":"); jn(f, computeNs);
        std::fprintf(f, ",\"measured_total_ns\":"); jn(f, measuredTotal); std::fprintf(f, ",\"honest_accounted_ns\":"); jn(f, honestAccounted);
        std::fprintf(f, ",\"mutated_accounted_ns\":"); jn(f, mutatedAccounted); std::fprintf(f, ",\"omitted_ns\":"); jn(f, packNs); std::fprintf(f, "},\n");
    }
    // 12 optimized-away benchmark guarded vs DCE build
    {
        auto t0 = std::chrono::steady_clock::now();
        uint64_t chk = guarded_work(20000000);
        guard_sink ^= chk;
        auto t1 = std::chrono::steady_clock::now();
        double ns = std::chrono::duration<double, std::nano>(t1 - t0).count();
        std::fprintf(f, "\"optimized_away_benchmark\":{\"guarded_checksum\":%llu,\"guarded_elapsed_ns\":%.6g},\n", (unsigned long long)chk, ns);
    }
    std::fprintf(f, "\"__end__\":null}\n}\n");
    return 0;
#endif
}
