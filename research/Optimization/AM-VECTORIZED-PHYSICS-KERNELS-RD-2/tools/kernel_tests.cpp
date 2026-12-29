// AM-VECTORIZED-PHYSICS-KERNELS-RD-2 Gate C/G kernel tail/unaligned/special-value tests.
#include "vp_common.hpp"
#include "vp_simd.hpp"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>
using namespace avp;

int main() {
    int failures = 0, checks = 0;
    auto check = [&](bool ok, const char* name) { checks++; if (!ok) { failures++; std::fprintf(stderr, "FAIL %s\n", name); } };
    // FP32 tails N=0,1,W-1,W,W+1 and unaligned buffers with canaries
    const size_t sizes32[] = {0, 1, 7, 8, 9};
    const int kinds[] = {simd::OP_ADD, simd::OP_MUL, simd::OP_FMA, simd::OP_DIV, simd::OP_SQRT, simd::OP_POLY5, simd::OP_CLAMP};
    for (size_t N : sizes32) {
        for (int kind : kinds) {
            std::vector<float> a(N + 3), b(N + 3), c(N + 3), ref(N + 3), out(N + 3), outAligned(N + 3);
            for (size_t i = 0; i < N + 3; ++i) { a[i] = 1.25f + float(i % 11) * 0.31f; b[i] = 2.0f; c[i] = 0.5f; out[i] = -999.0f; outAligned[i] = -999.0f; ref[i] = 0; }
            // unaligned pointers offset by 1 with canaries at [0] and [N+1],[N+2]
            float* ap = &a[1]; float* bp = &b[1]; float* cp = &c[1]; float* op = &out[1]; float* rp = &ref[1];
            simd::apply_scalar_f32(ap, bp, cp, rp, N, kind);
            simd::apply_avx2_f32(ap, bp, cp, op, N, kind, 2);
            simd::apply_avx2_f32(&a[0], &b[0], &c[0], &outAligned[0], N, kind, 2);
            check(out[0] == -999.0f && out[N + 1] == -999.0f && out[N + 2] == -999.0f, "canary unaligned");
            check(outAligned[N] == -999.0f || N == 0, "canary aligned tail");
            for (size_t i = 0; i < N; ++i) {
                double ev = ref[i + 1], gv = out[i + 1];
                double tol = (kind == simd::OP_POLY5) ? 1e-4 : 1e-6;
                bool ok = (ev == 0 && gv == 0) || std::abs(gv - ev) <= tol * (1.0 + std::abs(ev));
                check(ok, "f32 tail value");
            }
        }
    }
    // FP64 tails N=0,1,3,4,5
    const size_t sizes64[] = {0, 1, 3, 4, 5};
    for (size_t N : sizes64) {
        for (int kind : {simd::OP_ADD, simd::OP_MUL, simd::OP_FMA, simd::OP_DIV, simd::OP_SQRT, simd::OP_POLY5, simd::OP_CLAMP}) {
            std::vector<double> a(N + 3), b(N + 3), c(N + 3), ref(N + 3), out(N + 3);
            for (size_t i = 0; i < N + 3; ++i) { a[i] = 1.25 + double(i % 11) * 0.31; b[i] = 2.0; c[i] = 0.5; ref[i] = 0; out[i] = -999.0; }
            double* ap = &a[1]; double* bp = &b[1]; double* cp = &c[1]; double* op = &out[1]; double* rp = &ref[1];
            simd::apply_scalar_f64(ap, bp, cp, rp, N, kind);
            simd::apply_avx2_f64(ap, bp, cp, op, N, kind);
            check(out[0] == -999.0 && out[N + 1] == -999.0 && out[N + 2] == -999.0, "f64 canary");
            for (size_t i = 0; i < N; ++i) {
                double ev = ref[i + 1], gv = out[i + 1], tol = (kind == simd::OP_POLY5) ? 1e-12 : 1e-12;
                check(std::abs(gv - ev) <= tol * (1.0 + std::abs(ev)), "f64 tail value");
            }
        }
    }
    // rsqrt Newton 0/1/2 accuracy & guarded specials
    for (int it = 0; it < 3; ++it) {
        double maxRel = 0;
        for (int k = 0; k < 300; ++k) {
            float x = float(std::pow(10.0, -30.0 + 60.0 * k / 299.0));
            float g = simd::rsqrt_newton_scalar(x, it);
            double ex = 1.0 / std::sqrt(double(x));
            maxRel = std::max(maxRel, std::abs(double(g) - ex) / ex);
        }
        double tol = it == 0 ? 0.08 : (it == 1 ? 0.005 : 1e-5);
        check(maxRel <= tol, "rsqrt newton range accuracy");
        float sp[6] = {0.0f, -1.0f, std::numeric_limits<float>::infinity(), -std::numeric_limits<float>::infinity(), std::numeric_limits<float>::quiet_NaN(), 1e-45f};
        for (float x : sp) {
            float g = simd::rsqrt_guarded_scalar(x, it);
            bool ok;
            if (std::isnan(x)) ok = std::isnan(g);
            else if (x == 0.0f) ok = std::isinf(g) && g > 0;
            else if (x < 0.0f) ok = std::isnan(g);
            else if (std::isinf(x)) ok = (x > 0) ? (g == 0.0f) : std::isnan(g);
            else ok = std::isfinite(g) && g > 0;
            check(ok, "rsqrt guarded special");
        }
    }
    // reduction determinism and accuracy on cancellation set: 1.0 + 999999 * 1e-6 = 1.999999
    const size_t N = 1000000;
    std::vector<double> v(N, 1e-6); v[0] = 1.0;
    double r1 = simd::sum_naive(v.data(), N), r2 = simd::sum_kahan(v.data(), N), r3 = simd::sum_neumaier(v.data(), N), r4 = simd::sum_pairwise(v.data(), N);
    check(std::abs(r2 - 1.999999) < 1e-12 && std::abs(r3 - 1.999999) < 1e-12, "kahan/neumaier accuracy");
    check(std::abs(r2 - simd::sum_kahan(v.data(), N)) == 0.0, "determinism kahan");
    check(std::abs(r4 - 1.999999) < 1e-12, "pairwise accuracy");
    (void)r1;
    // determinism 3 repeats on a tail SIMD kernel
    std::vector<float> a(103), b(103, 2.0f), c(103, 0.5f), o1(103), o2(103), o3(103);
    for (size_t i = 0; i < a.size(); ++i) a[i] = 1.0f + float(i) * 0.01f;
    simd::apply_avx2_f32(a.data(), b.data(), c.data(), o1.data(), a.size(), simd::OP_POLY5, 2);
    simd::apply_avx2_f32(a.data(), b.data(), c.data(), o2.data(), a.size(), simd::OP_POLY5, 2);
    simd::apply_avx2_f32(a.data(), b.data(), c.data(), o3.data(), a.size(), simd::OP_POLY5, 2);
    check(std::memcmp(o1.data(), o2.data(), a.size() * sizeof(float)) == 0 && std::memcmp(o2.data(), o3.data(), a.size() * sizeof(float)) == 0, "determinism 3 repeats");
    std::printf("{\"checks\":%d,\"failures\":%d,\"kinds\":%zu,\"sizes\":[0,1,7,8,9],\"deterministic_repeats\":3}\n", checks, failures, sizeof(kinds) / sizeof(kinds[0]));
    return failures == 0 ? 0 : 1;
}
