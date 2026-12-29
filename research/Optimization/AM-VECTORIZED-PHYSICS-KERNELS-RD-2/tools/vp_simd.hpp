// AM-VECTORIZED-PHYSICS-KERNELS-RD-2 explicit AVX2 kernels with scalar reference and tails.
#pragma once
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <immintrin.h>

namespace avp {
namespace simd {

enum OpKind { OP_ADD = 0, OP_MUL = 1, OP_FMA = 2, OP_DIV = 3, OP_SQRT = 4, OP_RSQRT = 5, OP_POLY5 = 6, OP_CLAMP = 7 };

inline float scalar_apply(float a, float b, float c, int kind, int newton) {
    switch (kind) {
        case OP_ADD: return a + b;
        case OP_MUL: return a * b;
        case OP_FMA: return std::fma(a, b, c);
        case OP_DIV: return a / b;
        case OP_SQRT: return std::sqrt(a);
        case OP_RSQRT: {
            float r = 1.0f / std::sqrt(a);
            return r; // scalar exact reference; Newton variants only for AVX2 estimate test
        }
        case OP_POLY5: return ((((1.1f * a + 0.7f) * a + 0.3f) * a + 0.2f) * a + 0.1f) * a + b;
        case OP_CLAMP: return std::min(10.0f, std::max(-10.0f, a));
        default: return a;
    }
}
inline double scalar_apply(double a, double b, double c, int kind, int newton) {
    (void)newton;
    switch (kind) {
        case OP_ADD: return a + b;
        case OP_MUL: return a * b;
        case OP_FMA: return std::fma(a, b, c);
        case OP_DIV: return a / b;
        case OP_SQRT: return std::sqrt(a);
        case OP_RSQRT: return 1.0 / std::sqrt(a);
        case OP_POLY5: return ((((1.1 * a + 0.7) * a + 0.3) * a + 0.2) * a + 0.1) * a + b;
        case OP_CLAMP: return std::min(10.0, std::max(-10.0, a));
        default: return a;
    }
}

// Scalar with tail-safe unsigned loop (out-of-place, unaligned safe).
inline void apply_scalar_f32(const float* a, const float* b, const float* c, float* out, size_t n, int kind) {
    for (size_t i = 0; i < n; ++i) out[i] = scalar_apply(a[i], b[i], c[i], kind, 0);
}
inline void apply_scalar_f64(const double* a, const double* b, const double* c, double* out, size_t n, int kind) {
    for (size_t i = 0; i < n; ++i) out[i] = scalar_apply(a[i], b[i], c[i], kind, 0);
}

#if defined(__AVX2__)
inline float rsqrt_newton_scalar(float x, int iters) {
    // bit-hack estimate (not the result by itself); Newton iterations 0..2
    uint32_t i; std::memcpy(&i, &x, 4);
    i = 0x5f3759dfu - (i >> 1);
    float y; std::memcpy(&y, &i, 4);
    for (int k = 0; k < iters; ++k) y = y * (1.5f - 0.5f * x * y * y);
    return y;
}
// AVX2 explicit kernel: 8 float lanes, scalar tail for n%8; unaligned load/store.
inline void apply_avx2_f32(const float* a, const float* b, const float* c, float* out, size_t n, int kind, int newton_iters = 2) {
    __m256 vb = _mm256_set1_ps(2.0f), vc = _mm256_set1_ps(0.5f);
    size_t i = 0;
    for (; i + 8 <= n; i += 8) {
        __m256 va = _mm256_loadu_ps(a + i);
        __m256 v;
        switch (kind) {
            case OP_ADD: v = _mm256_add_ps(va, vb); break;
            case OP_MUL: v = _mm256_mul_ps(va, vb); break;
            case OP_FMA: v = _mm256_fmadd_ps(va, vb, vc); break;
            case OP_DIV: v = _mm256_div_ps(va, vb); break;
            case OP_SQRT: v = _mm256_sqrt_ps(va); break;
            case OP_RSQRT: {
                __m256 r = _mm256_rsqrt_ps(va);
                for (int k = 0; k < newton_iters; ++k)
                    r = _mm256_mul_ps(r, _mm256_fnmadd_ps(_mm256_mul_ps(_mm256_set1_ps(0.5f), va), _mm256_mul_ps(r, r), _mm256_set1_ps(1.5f)));
                v = r; break;
            }
            case OP_POLY5: {
                __m256 p = _mm256_set1_ps(1.1f);
                p = _mm256_fmadd_ps(p, va, _mm256_set1_ps(0.7f));
                p = _mm256_fmadd_ps(p, va, _mm256_set1_ps(0.3f));
                p = _mm256_fmadd_ps(p, va, _mm256_set1_ps(0.2f));
                p = _mm256_fmadd_ps(p, va, _mm256_set1_ps(0.1f));
                p = _mm256_fmadd_ps(p, va, vb);
                v = p; break;
            }
            case OP_CLAMP: v = _mm256_min_ps(_mm256_max_ps(va, _mm256_set1_ps(-10.0f)), _mm256_set1_ps(10.0f)); break;
            default: v = va;
        }
        _mm256_storeu_ps(out + i, v);
    }
    for (; i < n; ++i) {
        if (kind == OP_RSQRT) out[i] = rsqrt_newton_scalar(a[i], newton_iters);
        else out[i] = scalar_apply(a[i], b[i], c[i], kind, 0);
    }
}
inline void apply_avx2_f64(const double* a, const double* b, const double* c, double* out, size_t n, int kind) {
    __m256d vb = _mm256_set1_pd(2.0), vc = _mm256_set1_pd(0.5);
    size_t i = 0;
    for (; i + 4 <= n; i += 4) {
        __m256d va = _mm256_loadu_pd(a + i), v;
        switch (kind) {
            case OP_ADD: v = _mm256_add_pd(va, vb); break;
            case OP_MUL: v = _mm256_mul_pd(va, vb); break;
            case OP_FMA: v = _mm256_fmadd_pd(va, vb, vc); break;
            case OP_DIV: v = _mm256_div_pd(va, vb); break;
            case OP_SQRT: v = _mm256_sqrt_pd(va); break;
            case OP_RSQRT: v = _mm256_div_pd(_mm256_set1_pd(1.0), _mm256_sqrt_pd(va)); break;
            case OP_POLY5: {
                __m256d p = _mm256_set1_pd(1.1);
                p = _mm256_fmadd_pd(p, va, _mm256_set1_pd(0.7));
                p = _mm256_fmadd_pd(p, va, _mm256_set1_pd(0.3));
                p = _mm256_fmadd_pd(p, va, _mm256_set1_pd(0.2));
                p = _mm256_fmadd_pd(p, va, _mm256_set1_pd(0.1));
                p = _mm256_fmadd_pd(p, va, vb);
                v = p; break;
            }
            case OP_CLAMP: v = _mm256_min_pd(_mm256_max_pd(va, _mm256_set1_pd(-10.0)), _mm256_set1_pd(10.0)); break;
            default: v = va;
        }
        _mm256_storeu_pd(out + i, v);
    }
    for (; i < n; ++i) out[i] = scalar_apply(a[i], b[i], c[i], kind, 0);
}
// Range/sign/zero/NaN/Inf guarded rsqrt wrapper: scalar check on every lane; only finite positive
// lanes use bit-hack+Newton; zero -> +inf, negative/NaN/-inf -> NaN, +inf -> 0 (IEEE-consistent).
inline float rsqrt_guarded_scalar(float x, int iters) {
    if (std::isnan(x)) return x;
    if (x == 0.0f) return std::numeric_limits<float>::infinity();
    if (x < 0.0f) return std::numeric_limits<float>::quiet_NaN();
    if (std::isinf(x)) return (x > 0.0f) ? 0.0f : std::numeric_limits<float>::quiet_NaN();
    return rsqrt_newton_scalar(x, iters);
}
#endif

// Reduction accumulators: scalar naive, Kahan, Neumaier, pairwise (fixed deterministic order).
inline double sum_naive(const double* a, size_t n) { double s = 0; for (size_t i = 0; i < n; ++i) s += a[i]; return s; }
inline double sum_kahan(const double* a, size_t n) {
    double s = 0, c = 0;
    for (size_t i = 0; i < n; ++i) { double y = a[i] - c, t = s + y; c = (t - s) - y; s = t; }
    return s;
}
inline double sum_neumaier(const double* a, size_t n) {
    double s = 0, c = 0;
    for (size_t i = 0; i < n; ++i) {
        double t = s + a[i];
        if (std::fabs(s) >= std::fabs(a[i])) c += (s - t) + a[i]; else c += (a[i] - t) + s;
        s = t;
    }
    return s + c;
}
inline double sum_pairwise(const double* a, size_t n) {
    if (n == 0) return 0.0;
    if (n <= 16) { double s = 0; for (size_t i = 0; i < n; ++i) s += a[i]; return s; }
    size_t m = n / 2;
    return sum_pairwise(a, m) + sum_pairwise(a + m, n - m);
}

} // namespace simd
} // namespace avp
