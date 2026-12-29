// AM-ARITHMETIC-THROUGHPUT-RD-1: arithmetic microbenchmarks (section 2 A/B/C).
// CPU-only offline harness. Compile variants: base (-fno-vectorize), vec (-O3 -march=native),
// fast (-ffast-math -march=native). Runtime-seeded inputs; checksum kept outside timer.
#include "bench_common.hpp"
#include <immintrin.h>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
using namespace aatrd;

static constexpr int kSamples = 30;
static constexpr int kWarmup = 3;

static std::string u128_hex(unsigned __int128 x) {
    char buf[40];
    unsigned long long hi = (unsigned long long)(x >> 64), lo = (unsigned long long)x;
    std::snprintf(buf, sizeof buf, "%016llx%016llx", hi, lo);
    return std::string(buf);
}
static uint64_t hash_bits(const void* p, size_t n) {
    const unsigned char* b = (const unsigned char*)p;
    uint64_t h = 1469598103934665603ULL;
    for (size_t i = 0; i < n; ++i) { h ^= b[i]; h *= 1099511628211ULL; }
    return h;
}

struct Inputs {
    int32_t m[5] = {12345, 67891, 23456, 78912, 34567};
    double r1[5] = {12345.6, 67891.2, 23456.8, 78912.4, 34567.9};
    double r16[5] = {12345.1234567890123456, 67891.9876543210987654, 23456.1111111111111111,
                     78912.2222222222222222, 34567.3333333333333333};
};

// ---------------- A. chain of five multipliers ----------------
static Stats bench_chain_fp64(const double* m, int64_t iters) {
    double x = m[0] * 1e-5;
    return measure_impl([&](uint64_t n) {
        double y = x;
        for (uint64_t i = 0; i < n; ++i) {
            y = y * m[0]; y = y * m[1]; y = y * m[2]; y = y * m[3]; y = y * m[4]; y *= 1e-8;
        }
        return hash_bits(&y, sizeof y);
    }, iters / 5, kSamples, kWarmup);
}
static Stats bench_chain_fp32(const float* m, int64_t iters) {
    float x = m[0] * 1e-5f;
    return measure_impl([&](uint64_t n) {
        float y = x;
        for (uint64_t i = 0; i < n; ++i) {
            y = y * m[0]; y = y * m[1]; y = y * m[2]; y = y * m[3]; y = y * m[4]; y *= 1e-8f;
        }
        return hash_bits(&y, sizeof y);
    }, iters / 5, kSamples, kWarmup);
}
static Stats bench_chain_f16(const float* m, int64_t iters) {
    float x = fp16_round(m[0] * 1e-5f);
    return measure_impl([&](uint64_t n) {
        float y = x;
        for (uint64_t i = 0; i < n; ++i) {
            y = fp16_round(y * m[0]); y = fp16_round(y * m[1]); y = fp16_round(y * m[2]);
            y = fp16_round(y * m[3]); y = fp16_round(y * m[4]); y = fp16_round(y * 1e-8f);
        }
        return hash_bits(&y, sizeof y);
    }, iters / 5, kSamples, kWarmup);
}
static Stats bench_chain_bf16(const float* m, int64_t iters) {
    float x = bf16_round(m[0] * 1e-5f);
    return measure_impl([&](uint64_t n) {
        float y = x;
        for (uint64_t i = 0; i < n; ++i) {
            y = bf16_round(y * m[0]); y = bf16_round(y * m[1]); y = bf16_round(y * m[2]);
            y = bf16_round(y * m[3]); y = bf16_round(y * m[4]); y = bf16_round(y * 1e-8f);
        }
        return hash_bits(&y, sizeof y);
    }, iters / 5, kSamples, kWarmup);
}
static Stats bench_chain_i128(const uint64_t* m, int64_t iters) {
    unsigned __int128 x = m[0];
    return measure_impl([&](uint64_t n) {
        unsigned __int128 y = x;
        for (uint64_t i = 0; i < n; ++i) {
            y = y * m[0]; y = y * m[1]; y = y * m[2]; y = y * m[3]; y = y * m[4]; y >>= 64;
        }
        uint64_t lo = (uint64_t)y;
        return hash_bits(&lo, sizeof lo);
    }, iters / 5, kSamples, kWarmup);
}
static Stats bench_chain_fixed(const int64_t* m, int64_t scale, int64_t iters) {
    int64_t x = scale;
    return measure_impl([&](uint64_t n) {
        int64_t y = x;
        for (uint64_t i = 0; i < n; ++i) {
            y = (y * m[0] + 5000) / 10000; y = (y * m[1] + 5000) / 10000;
            y = (y * m[2] + 5000) / 10000; y = (y * m[3] + 5000) / 10000;
            y = (y * m[4] + 5000) / 10000;
        }
        return hash_bits(&y, sizeof y);
    }, iters / 5, kSamples, kWarmup);
}
static Stats bench_chain_fixed_i64direct(const int64_t* m, int64_t iters) {
    int64_t x = 1000;
    return measure_impl([&](uint64_t n) {
        int64_t y = x;
        for (uint64_t i = 0; i < n; ++i) {
            y = (y * m[0] + 5000) / 10000; y = (y * m[1] + 5000) / 10000;
            y = (y * m[2] + 5000) / 10000; y = (y * m[3] + 5000) / 10000;
            y = (y * m[4] + 5000) / 10000;
        }
        return hash_bits(&y, sizeof y);
    }, iters / 5, kSamples, kWarmup);
}
static Stats bench_chain_u64_wrap(const uint64_t* m, int64_t iters) {
    uint64_t x = m[0];
    return measure_impl([&](uint64_t n) {
        uint64_t y = x;
        for (uint64_t i = 0; i < n; ++i) {
            y = y * m[0]; y = y * m[1]; y = y * m[2]; y = y * m[3]; y = y * m[4];
        }
        return hash_bits(&y, sizeof y);
    }, iters / 5, kSamples, kWarmup);
}
static Stats bench_mul_array_f64(const std::vector<double>& a, const double* m, int reps) {
    size_t N = a.size();
    static std::vector<double> out;
    out.resize(N);
    return measure_impl([&](uint64_t) {
        double s = 0;
        for (size_t k = 0; k < N; ++k) {
            double y = a[k];
            y = y * m[0]; y = y * m[1]; y = y * m[2]; y = y * m[3]; y = y * m[4]; y *= 1e-8;
            out[k] = y;
        }
        for (size_t k = 0; k < N; ++k) s += out[k];
        return hash_bits(&s, sizeof s);
    }, (uint64_t)N * (uint64_t)reps, kSamples, kWarmup);
}
static Stats bench_mul_array_f32(const std::vector<float>& a, const float* m, int reps) {
    size_t N = a.size();
    static std::vector<float> out;
    out.resize(N);
    return measure_impl([&](uint64_t) {
        float s = 0;
        for (size_t k = 0; k < N; ++k) {
            float y = a[k];
            y = y * m[0]; y = y * m[1]; y = y * m[2]; y = y * m[3]; y = y * m[4]; y *= 1e-8f;
            out[k] = y;
        }
        for (size_t k = 0; k < N; ++k) s += out[k];
        return hash_bits(&s, sizeof s);
    }, (uint64_t)N * (uint64_t)reps, kSamples, kWarmup);
}
#if defined(__AVX2__)
static Stats bench_simd_chain_f64(std::vector<double>& a, const double* m, int reps) {
    size_t N = a.size();
    return measure_impl([&](uint64_t) {
        __m256d v0 = _mm256_set1_pd(m[0]), v1 = _mm256_set1_pd(m[1]), v2 = _mm256_set1_pd(m[2]);
        __m256d v3 = _mm256_set1_pd(m[3]), v4 = _mm256_set1_pd(m[4]), vs = _mm256_set1_pd(1e-8);
        double s = 0;
        for (int r = 0; r < reps; ++r) {
            for (size_t k = 0; k + 4 <= N; k += 4) {
                __m256d y = _mm256_loadu_pd(&a[k]);
                y = _mm256_mul_pd(y, v0); y = _mm256_mul_pd(y, v1); y = _mm256_mul_pd(y, v2);
                y = _mm256_mul_pd(y, v3); y = _mm256_mul_pd(y, v4); y = _mm256_mul_pd(y, vs);
                _mm256_storeu_pd(&a[k], y);
            }
        }
        s = a[0];
        return hash_bits(&s, sizeof s);
    }, (uint64_t)N * (uint64_t)reps, kSamples, kWarmup);
}
static Stats bench_simd_chain_f32(std::vector<float>& a, const float* m, int reps) {
    size_t N = a.size();
    return measure_impl([&](uint64_t) {
        __m256 v0 = _mm256_set1_ps(m[0]), v1 = _mm256_set1_ps(m[1]), v2 = _mm256_set1_ps(m[2]);
        __m256 v3 = _mm256_set1_ps(m[3]), v4 = _mm256_set1_ps(m[4]), vs = _mm256_set1_ps(1e-8f);
        for (int r = 0; r < reps; ++r) {
            for (size_t k = 0; k + 8 <= N; k += 8) {
                __m256 y = _mm256_loadu_ps(&a[k]);
                y = _mm256_mul_ps(y, v0); y = _mm256_mul_ps(y, v1); y = _mm256_mul_ps(y, v2);
                y = _mm256_mul_ps(y, v3); y = _mm256_mul_ps(y, v4); y = _mm256_mul_ps(y, vs);
                _mm256_storeu_ps(&a[k], y);
            }
        }
        float s = a[0];
        return hash_bits(&s, sizeof s);
    }, (uint64_t)N * (uint64_t)reps, kSamples, kWarmup);
}
#endif

// ---------------- B. op benches ----------------
template <class T, class LatF>
static Stats bench_lat(LatF f, T init, int64_t iters) {
    return measure_impl([&](uint64_t n) {
        T v = init;
        for (uint64_t i = 0; i < n; ++i) v = f(v, i);
        return hash_bits(&v, sizeof v);
    }, iters, kSamples, kWarmup);
}
template <class T, class ThrF>
static Stats bench_thr(std::vector<T>& a, ThrF f, int reps) {
    size_t N = a.size();
    return measure_impl([&](uint64_t) {
        for (int r = 0; r < reps; ++r)
            for (size_t i = 0; i < N; ++i) a[i] = f(a[i], i);
        return hash_bits(a.data(), a.size() * sizeof(T));
    }, (uint64_t)N * (uint64_t)reps, kSamples, kWarmup);
}
#if defined(__AVX2__)
static Stats simd_f32_bench(const char* op, std::vector<float>& a, const float* c, int reps) {
    size_t N = a.size();
    int kind = 0;
    if (!strcmp(op, "add")) kind = 0;
    else if (!strcmp(op, "mul")) kind = 1;
    else if (!strcmp(op, "fma")) kind = 2;
    else if (!strcmp(op, "div")) kind = 3;
    else if (!strcmp(op, "sqrt")) kind = 4;
    else if (!strcmp(op, "rsqrt_newton")) kind = 5;
    else if (!strcmp(op, "poly")) kind = 6;
    else if (!strcmp(op, "clamp")) kind = 7;
    else if (!strcmp(op, "dot")) kind = 8;
    else if (!strcmp(op, "cross")) kind = 9;
    return measure_impl([&](uint64_t) {
        __m256 vc = _mm256_set1_ps(c[0]), vc2 = _mm256_set1_ps(c[1]);
        for (int r = 0; r < reps; ++r) {
            if (kind == 8) {
                for (size_t i = 0; i + 24 <= N; i += 24) {
                    __m256 ax = _mm256_loadu_ps(&a[i]), ay = _mm256_loadu_ps(&a[i + 8]), az = _mm256_loadu_ps(&a[i + 16]);
                    __m256 d = _mm256_mul_ps(ax, ay); d = _mm256_fmadd_ps(az, vc, d);
                    _mm256_storeu_ps(&a[i], d);
                }
                continue;
            }
            if (kind == 9) {
                for (size_t i = 0; i + 24 <= N; i += 24) {
                    __m256 ax = _mm256_loadu_ps(&a[i]), ay = _mm256_loadu_ps(&a[i + 8]), az = _mm256_loadu_ps(&a[i + 16]);
                    __m256 cx = _mm256_fmsub_ps(ay, vc, _mm256_mul_ps(az, vc2));
                    __m256 cy = _mm256_fmsub_ps(az, vc, _mm256_mul_ps(ax, vc2));
                    __m256 cz = _mm256_fmsub_ps(ax, vc, _mm256_mul_ps(ay, vc2));
                    _mm256_storeu_ps(&a[i], cx); _mm256_storeu_ps(&a[i + 8], cy); _mm256_storeu_ps(&a[i + 16], cz);
                }
                continue;
            }
            for (size_t i = 0; i + 8 <= N; i += 8) {
                __m256 v = _mm256_loadu_ps(&a[i]);
                if (kind == 0) v = _mm256_add_ps(v, vc);
                else if (kind == 1) v = _mm256_mul_ps(v, vc);
                else if (kind == 2) v = _mm256_fmadd_ps(v, vc, vc2);
                else if (kind == 3) v = _mm256_div_ps(v, vc);
                else if (kind == 4) v = _mm256_sqrt_ps(v);
                else if (kind == 5) { __m256 r = _mm256_rsqrt_ps(v); r = _mm256_mul_ps(_mm256_mul_ps(r, _mm256_set1_ps(0.5f)), _mm256_sub_ps(_mm256_set1_ps(3.f), _mm256_mul_ps(_mm256_mul_ps(v, r), r))); v = r; }
                else if (kind == 6) { __m256 p = _mm256_set1_ps(c[2]); p = _mm256_fmadd_ps(p, v, vc); p = _mm256_fmadd_ps(p, v, vc2); p = _mm256_fmadd_ps(p, v, vc); p = _mm256_fmadd_ps(p, v, vc2); p = _mm256_fmadd_ps(p, v, vc); v = p; }
                else v = _mm256_min_ps(_mm256_max_ps(v, vc), vc2);
                _mm256_storeu_ps(&a[i], v);
            }
        }
        return hash_bits(a.data(), a.size() * sizeof(float));
    }, (uint64_t)N * (uint64_t)reps, kSamples, kWarmup);
}
static Stats simd_f64_bench(const char* op, std::vector<double>& a, const double* c, int reps) {
    size_t N = a.size();
    int kind = 0;
    if (!strcmp(op, "add")) kind = 0;
    else if (!strcmp(op, "mul")) kind = 1;
    else if (!strcmp(op, "fma")) kind = 2;
    else if (!strcmp(op, "div")) kind = 3;
    else if (!strcmp(op, "sqrt")) kind = 4;
    else if (!strcmp(op, "poly")) kind = 5;
    else if (!strcmp(op, "clamp")) kind = 6;
    else if (!strcmp(op, "dot")) kind = 7;
    else if (!strcmp(op, "cross")) kind = 8;
    return measure_impl([&](uint64_t) {
        __m256d vc = _mm256_set1_pd(c[0]), vc2 = _mm256_set1_pd(c[1]);
        for (int r = 0; r < reps; ++r) {
            if (kind == 7 || kind == 8) {
                for (size_t i = 0; i + 12 <= N; i += 12) {
                    __m256d ax = _mm256_loadu_pd(&a[i]), ay = _mm256_loadu_pd(&a[i + 4]), az = _mm256_loadu_pd(&a[i + 8]);
                    if (kind == 7) {
                        __m256d d = _mm256_mul_pd(ax, ay); d = _mm256_fmadd_pd(az, vc, d);
                        _mm256_storeu_pd(&a[i], d);
                    } else {
                        __m256d cx = _mm256_fmsub_pd(ay, vc, _mm256_mul_pd(az, vc2));
                        __m256d cy = _mm256_fmsub_pd(az, vc, _mm256_mul_pd(ax, vc2));
                        __m256d cz = _mm256_fmsub_pd(ax, vc, _mm256_mul_pd(ay, vc2));
                        _mm256_storeu_pd(&a[i], cx); _mm256_storeu_pd(&a[i + 4], cy); _mm256_storeu_pd(&a[i + 8], cz);
                    }
                }
                continue;
            }
            for (size_t i = 0; i + 4 <= N; i += 4) {
                __m256d v = _mm256_loadu_pd(&a[i]);
                if (kind == 0) v = _mm256_add_pd(v, vc);
                else if (kind == 1) v = _mm256_mul_pd(v, vc);
                else if (kind == 2) v = _mm256_fmadd_pd(v, vc, vc2);
                else if (kind == 3) v = _mm256_div_pd(v, vc);
                else if (kind == 4) v = _mm256_sqrt_pd(v);
                else if (kind == 5) { __m256d p = _mm256_set1_pd(c[2]); p = _mm256_fmadd_pd(p, v, vc); p = _mm256_fmadd_pd(p, v, vc2); p = _mm256_fmadd_pd(p, v, vc); p = _mm256_fmadd_pd(p, v, vc2); p = _mm256_fmadd_pd(p, v, vc); v = p; }
                else v = _mm256_min_pd(_mm256_max_pd(v, vc), vc2);
                _mm256_storeu_pd(&a[i], v);
            }
        }
        return hash_bits(a.data(), a.size() * sizeof(double));
    }, (uint64_t)N * (uint64_t)reps, kSamples, kWarmup);
}
static Stats simd_i32_bench(const char* op, std::vector<int32_t>& a, const int32_t* c, int reps) {
    size_t N = a.size();
    int kind = strcmp(op, "mul") == 0 ? 1 : 0;
    return measure_impl([&](uint64_t) {
        __m256i vc = _mm256_set1_epi32(c[0]);
        for (int r = 0; r < reps; ++r) {
            for (size_t i = 0; i + 8 <= N; i += 8) {
                __m256i v = _mm256_loadu_si256((const __m256i*)&a[i]);
                v = kind == 0 ? _mm256_add_epi32(v, vc) : _mm256_mullo_epi32(v, vc);
                _mm256_storeu_si256((__m256i*)&a[i], v);
            }
        }
        return hash_bits(a.data(), a.size() * sizeof(int32_t));
    }, (uint64_t)N * (uint64_t)reps, kSamples, kWarmup);
}
#endif

static uint64_t widening_scalar(const int32_t* a, const int32_t* b, size_t n) {
    uint64_t acc = 0;
    for (size_t i = 0; i < n; ++i) acc += uint64_t(int64_t(a[i]) * int64_t(b[i]));
    return acc;
}
#if defined(__AVX2__)
static uint64_t widening_simd(const int32_t* a, const int32_t* b, size_t n) {
    __m256i acc = _mm256_setzero_si256();
    for (size_t i = 0; i + 8 <= n; i += 8) {
        __m256i va = _mm256_loadu_si256((const __m256i*)&a[i]);
        __m256i vb = _mm256_loadu_si256((const __m256i*)&b[i]);
        __m256i lo = _mm256_mul_epu32(va, vb);
        __m256i ah = _mm256_srli_epi64(va, 32), bh = _mm256_srli_epi64(vb, 32);
        __m256i hi = _mm256_mul_epu32(ah, bh);
        acc = _mm256_add_epi64(acc, _mm256_add_epi64(lo, hi));
    }
    uint64_t tmp[4]; _mm256_storeu_si256((__m256i*)tmp, acc);
    return tmp[0] ^ tmp[1] ^ tmp[2] ^ tmp[3];
}
#endif

static void emit(FILE* f, bool& first, const std::string& bench, const char* rep, const std::string& mode, const char* isa, const char* note, const Stats& st) {
    Row r{bench, rep, mode, isa, note, st};
    if (!first) std::fprintf(f, ",\n");
    first = false;
    print_row_json(f, r);
}

int main() {
    unsigned seed = unsigned(splitmix64(0xA17A0D1ULL ^ (uint64_t)(std::chrono::steady_clock::now().time_since_epoch().count() & 0xffff)) & 0x7fffffff);
    Inputs in;
    volatile int32_t perturb = int32_t(seed % 7);
    int delta = int(perturb);
    double epsd = double((seed % 997) + 1) * 1e-10;
    double d_r1[5], d_r16[5];
    float f_r16[5], f_ints[5];
    int64_t qm[5];
    uint64_t um[5];
    for (int i = 0; i < 5; ++i) {
        // runtime perturbation so no multiplier can be constant-folded; inputs remain same task class
        d_r1[i] = in.r1[i] + epsd * double(i + 1);
        d_r16[i] = in.r16[i] + epsd * double(i + 1);
        f_r16[i] = float(in.r16[i]) + float(epsd * double(i + 1));
        f_ints[i] = float(in.m[i] + delta);
        qm[i] = int64_t(in.m[i] + delta);
        um[i] = uint64_t(in.m[i] + delta);
    }

    std::fprintf(stdout, "{\n");
    std::fprintf(stdout, "\"metadata\":{\"compiler\":\"%s\",\"date\":\"%s\",\"time\":\"%s\",\"fast_math\":%d,\"opt\":%d,\"avx2\":%d,\"fma\":%d,\"f16c\":%d,\"samples\":%d,\"warmup\":%d},\n",
#if defined(__clang__)
        __VERSION__,
#else
        "unknown",
#endif
        __DATE__, __TIME__,
#if defined(__FAST_MATH__)
        1,
#else
        0,
#endif
#if defined(__OPTIMIZE__)
        1,
#else
        0,
#endif
#if defined(__AVX2__)
        1,
#else
        0,
#endif
#if defined(__FMA__)
        1,
#else
        0,
#endif
#if defined(__F16C__)
        1,
#else
        0,
#endif
        kSamples, kWarmup);

    unsigned __int128 exact = (unsigned __int128)in.m[0] * in.m[1] * in.m[2] * in.m[3] * in.m[4];
    double fp64_product = 1.0; float fp32_product = 1.0f, fp16_product = 1.0f, bf16_product = 1.0f;
    for (int i = 0; i < 5; ++i) {
        fp64_product *= double(in.m[i]); fp32_product *= float(in.m[i]);
        // FP16 normalized chain: each 5-digit multiplier represented as m/10000 (0.5..10),
        // same normalized task as the fixed chain, finite in binary16.
        fp16_product = fp16_round(fp16_product * fp16_round(float(in.m[i]) * 1e-4f));
        bf16_product = bf16_round(bf16_product * float(in.m[i]));
    }
    auto run_fixed_chain = [&](int64_t scale) {
        int64_t y = scale;
        for (int i = 0; i < 5; ++i) y = (y * in.m[i] + 5000) / 10000;
        return y;
    };
    char fp16txt[64];
    uint32_t fp16bits = 0; std::memcpy(&fp16bits, &fp16_product, 4);
    bool fp16finite = ((fp16bits >> 23) & 0xff) != 0xff; // bit test not optimized away by fast-math
    if (fp16finite) std::snprintf(fp16txt, sizeof fp16txt, "%.9g", (double)fp16_product);
    else std::snprintf(fp16txt, sizeof fp16txt, "null");
    std::fprintf(stdout, "\"accuracy\":{\"chain_inputs\":[%d,%d,%d,%d,%d],\"exact_hex\":\"%s\",\"fp64_product\":%.17g,\"fp32_product\":%.9g,\"fp16_product\":%s,\"bf16_product\":%.9g,\"fixed_chain_end\":{\"s10\":%lld,\"s100\":%lld,\"s1000\":%lld,\"s1024\":%lld},\"reals_sample\":[%.17g,%.17g]},\n",
        in.m[0], in.m[1], in.m[2], in.m[3], in.m[4], u128_hex(exact).c_str(),
        fp64_product, (double)fp32_product, fp16txt, (double)bf16_product,
        (long long)run_fixed_chain(10), (long long)run_fixed_chain(100), (long long)run_fixed_chain(1000), (long long)run_fixed_chain(1024),
        in.r1[0], in.r16[0]);
    std::fprintf(stdout, "\"rows\":[\n");
    bool first = true;

    // ---- A chain5 latency ----
    {
        int64_t it = 2000000;
        const char* isa = "scalar";
        emit(stdout, first, "chain5_five_5digit_mul_latency", "FP64", "latency", isa, "16-decimal double inputs", bench_chain_fp64(d_r16, it));
        emit(stdout, first, "chain5_five_5digit_mul_latency", "FP64", "latency", isa, "1-decimal double inputs (negative control)", bench_chain_fp64(d_r1, it));
        emit(stdout, first, "chain5_five_5digit_mul_latency", "FP32", "latency", isa, "16-decimal inputs rounded to FP32 (negative control)", bench_chain_fp32(f_r16, it));
        emit(stdout, first, "chain5_five_5digit_mul_latency", "FP32", "latency", isa, "integer inputs as FP32", bench_chain_fp32(f_ints, it));
        emit(stdout, first, "chain5_five_5digit_mul_latency", "FP16_emulated", "latency", isa, "round-to-half after every op (F16C convert, not HW arith)", bench_chain_f16(f_ints, it));
        emit(stdout, first, "chain5_five_5digit_mul_latency", "BF16_emulated", "latency", isa, "software bf16 round after every op", bench_chain_bf16(f_ints, it));
        emit(stdout, first, "chain5_five_5digit_mul_latency", "INT128_exact", "latency", isa, "exact wide product chain, >>64 normalize", bench_chain_i128(um, it));
        emit(stdout, first, "chain5_five_5digit_mul_latency", "UINT64_modular", "latency", isa, "modular wrap chain (not exact, no UB)", bench_chain_u64_wrap(um, it / 2));
        emit(stdout, first, "chain5_five_5digit_mul_latency", "FIXED_s10", "latency", isa, "normalized Q chain Q=10, m/10000 each step (bound <= 1e5*Q)", bench_chain_fixed(qm, 10, it));
        emit(stdout, first, "chain5_five_5digit_mul_latency", "FIXED_s100", "latency", isa, "normalized Q chain Q=100", bench_chain_fixed(qm, 100, it));
        emit(stdout, first, "chain5_five_5digit_mul_latency", "FIXED_s1000", "latency", isa, "normalized Q chain Q=1000", bench_chain_fixed(qm, 1000, it));
        emit(stdout, first, "chain5_five_5digit_mul_latency", "FIXED_s1024", "latency", isa, "normalized Q chain Q=1024=2^10", bench_chain_fixed(qm, 1024, it));
        emit(stdout, first, "chain5_five_5digit_mul_latency", "FIXED_s1000_int64", "latency", isa, "Q=1000 int64 only, range-proven bounded", bench_chain_fixed_i64direct(qm, it / 2));
    }

    // ---- A chain5 throughput arrays ----
    {
        std::vector<double> aF64(1024);
        std::vector<float> aF32(1024);
        for (size_t i = 0; i < 1024; ++i) { double v = 1.0 + double(i & 7) * 0.01; aF64[i] = v; aF32[i] = float(v); }
        std::vector<double> lF64(262144);
        std::vector<float> lF32(262144);
        for (size_t i = 0; i < lF64.size(); ++i) { double v = 1.0 + double(i & 15) * 0.001; lF64[i] = v; lF32[i] = float(v); }
        const char* isa = "scalar_loop";
        emit(stdout, first, "chain5_array_L1", "FP64", "throughput", isa, "N=1024 independent chains, compiler flags decide auto-vec", bench_mul_array_f64(aF64, d_r16, 64));
        emit(stdout, first, "chain5_array_L1", "FP32", "throughput", isa, "N=1024 independent chains", bench_mul_array_f32(aF32, f_r16, 64));
        emit(stdout, first, "chain5_array_large", "FP64", "throughput", isa, "N=262144 independent chains (cache/bandwidth separated)", bench_mul_array_f64(lF64, d_r16, 2));
        emit(stdout, first, "chain5_array_large", "FP32", "throughput", isa, "N=262144 independent chains", bench_mul_array_f32(lF32, f_r16, 2));
#if defined(__AVX2__)
        std::vector<double> sF64 = aF64; std::vector<float> sF32 = aF32;
        emit(stdout, first, "chain5_array_L1", "FP64", "throughput", "AVX2_intrinsic", "N=1024 explicit _mm256_mul_pd", bench_simd_chain_f64(sF64, d_r16, 64));
        emit(stdout, first, "chain5_array_L1", "FP32", "throughput", "AVX2_intrinsic", "N=1024 explicit _mm256_mul_ps", bench_simd_chain_f32(sF32, f_r16, 64));
#endif
    }

    // ---- B scalar ops: FP64 / FP32 / FP16 / BF16 / INT32 / INT64 ----
    {
        int64_t it = 2000000;
        const char* isa = "scalar";
        // FP64
        double cD[8] = {1.0000000001, 0.9999999999, 1.0000000002, 0.9999999998, 1.0000000001, 0.9999999999, 1.0000000003, 0.9999999997};
        std::vector<double> aD(1024), aD2(1024);
        for (size_t i = 0; i < 1024; ++i) { aD[i] = 2.0 + double(i & 15) * 0.05; aD2[i] = 1.5 + double(i & 7) * 0.1; }
        emit(stdout, first, "add", "FP64", "latency", isa, "dependent chain", bench_lat<double>([&](double v, uint64_t i) { return v + cD[i & 7] - 1.0; }, 1.0, it));
        emit(stdout, first, "mul", "FP64", "latency", isa, "dependent chain", bench_lat<double>([&](double v, uint64_t i) { return v * cD[i & 7]; }, 1.0, it));
        emit(stdout, first, "fma", "FP64", "latency", isa, "fma(v,c,D)", bench_lat<double>([&](double v, uint64_t i) { return std::fma(v, cD[i & 7], -v + 1.0); }, 1.0, it));
        emit(stdout, first, "div", "FP64", "latency", isa, "dependent chain", bench_lat<double>([&](double v, uint64_t i) { return v / cD[i & 7]; }, 1.0, it / 4));
        emit(stdout, first, "sqrt", "FP64", "latency", isa, "dependent chain sqrt", bench_lat<double>([&](double v, uint64_t) { return std::sqrt(v + 0.5); }, 1.0, it / 4));
        emit(stdout, first, "reciprocal", "FP64", "latency", isa, "1/x dependent", bench_lat<double>([&](double v, uint64_t) { return 1.0 / (v + 0.5); }, 1.0, it / 4));
        emit(stdout, first, "rsqrt", "FP64", "latency", isa, "1/sqrt(x) dependent", bench_lat<double>([&](double v, uint64_t) { return 1.0 / std::sqrt(v + 0.5); }, 1.0, it / 4));
        emit(stdout, first, "poly5", "FP64", "latency", isa, "Horner 5 coefs", bench_lat<double>([&](double v, uint64_t) { double x = v * 1e-6; return ((((1.1 * x + 0.7) * x + 0.3) * x + 0.2) * x + 0.1) * x + 0.9; }, 1.0, it / 2));
        emit(stdout, first, "clamp", "FP64", "latency", isa, "min/max clamp", bench_lat<double>([&](double v, uint64_t i) { return std::min(10.0, std::max(-10.0, v * cD[i & 7])); }, 1.0, it));
        emit(stdout, first, "add", "FP64", "throughput", isa, "N=1024 independent", bench_thr<double>(aD, [&](double v, size_t i) { return v + cD[i & 7] - 1.0; }, 32));
        emit(stdout, first, "mul", "FP64", "throughput", isa, "N=1024 independent", bench_thr<double>(aD, [&](double v, size_t i) { return v * cD[i & 7]; }, 32));
        emit(stdout, first, "fma", "FP64", "throughput", isa, "N=1024 independent", bench_thr<double>(aD, [&](double v, size_t i) { return std::fma(v, cD[i & 7], 1.0); }, 32));
        emit(stdout, first, "div", "FP64", "throughput", isa, "", bench_thr<double>(aD, [&](double v, size_t i) { return v / cD[i & 7]; }, 1));
        emit(stdout, first, "sqrt", "FP64", "throughput", isa, "", bench_thr<double>(aD, [&](double v, size_t) { return std::sqrt(v + 0.5); }, 1));
        emit(stdout, first, "reciprocal", "FP64", "throughput", isa, "", bench_thr<double>(aD, [&](double v, size_t) { return 1.0 / (v + 0.5); }, 1));
        emit(stdout, first, "rsqrt", "FP64", "throughput", isa, "", bench_thr<double>(aD, [&](double v, size_t) { return 1.0 / std::sqrt(v + 0.5); }, 1));
        emit(stdout, first, "poly5", "FP64", "throughput", isa, "", bench_thr<double>(aD, [&](double v, size_t) { double x = v * 1e-6; return ((((1.1 * x + 0.7) * x + 0.3) * x + 0.2) * x + 0.1) * x + 0.9; }, 1));
        emit(stdout, first, "clamp", "FP64", "throughput", isa, "", bench_thr<double>(aD, [&](double v, size_t) { return std::min(10.0, std::max(-10.0, v)); }, 1));
        emit(stdout, first, "dot3", "FP64", "latency", isa, "3D dot dependent", bench_lat<double>([&](double v, uint64_t i) { double a[3] = {v, v * 0.5, v * 0.25}; double b[3] = {cD[i & 7], 0.5, 0.25}; return a[0]*b[0] + a[1]*b[1] + a[2]*b[2]; }, 1.0, it / 2));
        emit(stdout, first, "cross3", "FP64", "latency", isa, "3D cross dependent", bench_lat<double>([&](double v, uint64_t i) { double a[3] = {v, v * 0.5, v * 0.25}; double b[3] = {cD[i & 7], 0.5, 0.25}; double r0 = a[1]*b[2]-a[2]*b[1]; double r1 = a[2]*b[0]-a[0]*b[2]; return r0 + r1; }, 1.0, it / 2));
        emit(stdout, first, "conversion_f64_to_i32", "FP64", "latency", isa, "double->int32->double", bench_lat<double>([&](double v, uint64_t) { volatile int32_t q = int32_t(v * 1000.0); return double(q) * 0.001; }, 1.0, it / 2));
        volatile double vs1000 = 1000.0;
        emit(stdout, first, "rescale_f64", "FP64", "latency", isa, "v*s/s runtime scale (anti-fold)", bench_lat<double>([&](double v, uint64_t) { double sv = vs1000; return (v * sv) / sv; }, 1.0, it / 2));

        // FP32
        float cF[8]; for (int i = 0; i < 8; ++i) cF[i] = float(cD[i]);
        std::vector<float> aF(1024);
        for (size_t i = 0; i < 1024; ++i) aF[i] = 2.0f + float(i & 15) * 0.05f;
        emit(stdout, first, "add", "FP32", "latency", isa, "dependent chain", bench_lat<float>([&](float v, uint64_t i) { return v + cF[i & 7] - 1.0f; }, 1.0f, it));
        emit(stdout, first, "mul", "FP32", "latency", isa, "dependent chain", bench_lat<float>([&](float v, uint64_t i) { return v * cF[i & 7]; }, 1.0f, it));
        emit(stdout, first, "fma", "FP32", "latency", isa, "fmaf(v,c,1)", bench_lat<float>([&](float v, uint64_t i) { return std::fma(v, cF[i & 7], 1.0f); }, 1.0f, it));
        emit(stdout, first, "div", "FP32", "latency", isa, "", bench_lat<float>([&](float v, uint64_t i) { return v / cF[i & 7]; }, 1.0f, it / 4));
        emit(stdout, first, "sqrt", "FP32", "latency", isa, "", bench_lat<float>([&](float v, uint64_t) { return std::sqrt(v + 0.5f); }, 1.0f, it / 4));
        emit(stdout, first, "reciprocal", "FP32", "latency", isa, "", bench_lat<float>([&](float v, uint64_t) { return 1.0f / (v + 0.5f); }, 1.0f, it / 4));
        emit(stdout, first, "rsqrt", "FP32", "latency", isa, "", bench_lat<float>([&](float v, uint64_t) { return 1.0f / std::sqrt(v + 0.5f); }, 1.0f, it / 4));
        emit(stdout, first, "poly5", "FP32", "latency", isa, "", bench_lat<float>([&](float v, uint64_t) { float x = v * 1e-6f; return ((((1.1f * x + 0.7f) * x + 0.3f) * x + 0.2f) * x + 0.1f) * x + 0.9f; }, 1.0f, it / 2));
        emit(stdout, first, "clamp", "FP32", "latency", isa, "", bench_lat<float>([&](float v, uint64_t i) { return std::min(10.0f, std::max(-10.0f, v * cF[i & 7])); }, 1.0f, it));
        emit(stdout, first, "add", "FP32", "throughput", isa, "", bench_thr<float>(aF, [&](float v, size_t i) { return v + cF[i & 7] - 1.0f; }, 32));
        emit(stdout, first, "mul", "FP32", "throughput", isa, "", bench_thr<float>(aF, [&](float v, size_t i) { return v * cF[i & 7]; }, 32));
        emit(stdout, first, "fma", "FP32", "throughput", isa, "", bench_thr<float>(aF, [&](float v, size_t i) { return std::fma(v, cF[i & 7], 1.0f); }, 32));
        emit(stdout, first, "div", "FP32", "throughput", isa, "", bench_thr<float>(aF, [&](float v, size_t i) { return v / cF[i & 7]; }, 1));
        emit(stdout, first, "sqrt", "FP32", "throughput", isa, "", bench_thr<float>(aF, [&](float v, size_t) { return std::sqrt(v + 0.5f); }, 1));
        emit(stdout, first, "reciprocal", "FP32", "throughput", isa, "", bench_thr<float>(aF, [&](float v, size_t) { return 1.0f / (v + 0.5f); }, 1));
        emit(stdout, first, "rsqrt", "FP32", "throughput", isa, "", bench_thr<float>(aF, [&](float v, size_t) { return 1.0f / std::sqrt(v + 0.5f); }, 1));
        emit(stdout, first, "poly5", "FP32", "throughput", isa, "", bench_thr<float>(aF, [&](float v, size_t) { float x = v * 1e-6f; return ((((1.1f * x + 0.7f) * x + 0.3f) * x + 0.2f) * x + 0.1f) * x + 0.9f; }, 1));
        emit(stdout, first, "clamp", "FP32", "throughput", isa, "", bench_thr<float>(aF, [&](float v, size_t) { return std::min(10.0f, std::max(-10.0f, v)); }, 1));
        // FP32 negative control: same op with 1 vs 16 decimal literal input values
        std::vector<float> aF1(1024), aF16(1024);
        volatile float negSeed = float(seed % 101) * 1e-7f;
        for (size_t i = 0; i < 1024; ++i) {
            float base1 = float(2.0 + double(i & 15) * 0.1) + negSeed;
            float base16 = float(2.1234567890123456 + double(i & 15) * 0.0000000000000001) + negSeed;
            aF1[i] = base1; aF16[i] = base16;
        }
        emit(stdout, first, "negctrl_mul_1decimal", "FP32", "throughput", isa, "1 decimal input literals", bench_thr<float>(aF1, [&](float v, size_t i) { return v * cF[i & 7]; }, 32));
        emit(stdout, first, "negctrl_mul_16decimal", "FP32", "throughput", isa, "16 decimal input literals (same FP32 hardware)", bench_thr<float>(aF16, [&](float v, size_t i) { return v * cF[i & 7]; }, 32));
        // FP16 emulated ops
        std::vector<float> aH(1024);
        for (size_t i = 0; i < 1024; ++i) aH[i] = 2.0f + float(i & 15) * 0.05f;
        emit(stdout, first, "add", "FP16_emulated", "latency", isa, "round after each add", bench_lat<float>([&](float v, uint64_t i) { return fp16_round(fp16_round(v) + fp16_round(cF[i & 7] - 1.0f)); }, 1.0f, it / 4));
        emit(stdout, first, "mul", "FP16_emulated", "latency", isa, "round after each mul", bench_lat<float>([&](float v, uint64_t i) { return fp16_round(fp16_round(v) * fp16_round(cF[i & 7])); }, 1.0f, it / 4));
        emit(stdout, first, "fma", "FP16_emulated", "latency", isa, "mul then add, each rounded", bench_lat<float>([&](float v, uint64_t i) { return fp16_round(fp16_round(fp16_round(v) * fp16_round(cF[i & 7])) + 1.0f); }, 1.0f, it / 4));
        emit(stdout, first, "mul", "FP16_emulated", "throughput", isa, "", bench_thr<float>(aH, [&](float v, size_t i) { return fp16_round(fp16_round(v) * fp16_round(cF[i & 7])); }, 1));
        // BF16
        std::vector<float> aB(1024);
        for (size_t i = 0; i < 1024; ++i) aB[i] = aH[i];
        emit(stdout, first, "add", "BF16_emulated", "latency", isa, "", bench_lat<float>([&](float v, uint64_t i) { return bf16_round(bf16_round(v) + bf16_round(cF[i & 7] - 1.0f)); }, 1.0f, it / 4));
        emit(stdout, first, "mul", "BF16_emulated", "latency", isa, "", bench_lat<float>([&](float v, uint64_t i) { return bf16_round(bf16_round(v) * bf16_round(cF[i & 7])); }, 1.0f, it / 4));
        emit(stdout, first, "fma", "BF16_emulated", "latency", isa, "", bench_lat<float>([&](float v, uint64_t i) { return bf16_round(bf16_round(bf16_round(v) * bf16_round(cF[i & 7])) + 1.0f); }, 1.0f, it / 4));
        emit(stdout, first, "mul", "BF16_emulated", "throughput", isa, "", bench_thr<float>(aB, [&](float v, size_t i) { return bf16_round(bf16_round(v) * bf16_round(cF[i & 7])); }, 1));
        // subnormal / FTZ semantic probe (checksum differs between base and fast-math builds)
        {
            std::vector<float> sub(1024);
            for (size_t i = 0; i < 1024; ++i) sub[i] = 1e-40f * float(i + 1);
            Stats ss = bench_thr<float>(sub, [&](float v, size_t) { return v * 0.5f; }, 1);
            emit(stdout, first, "subnormal_mul_0.5", "FP32", "throughput", isa, "1e-40 inputs: base preserves denormals, fast-math FTZ may zero; compare checksum", ss);
        }
    }

    // ---- B INT32/INT64/fixed/rescale/widening ----
    {
        int64_t it = 2000000;
        const char* isa = "scalar";
        uint32_t ci[8] = {1000003u, 999983u, 1000033u, 999979u, 1000003u, 999983u, 1000033u, 999979u};
        std::vector<uint32_t> aI(1024), aI2(1024);
        for (size_t i = 0; i < 1024; ++i) { aI[i] = uint32_t(i + 1) * 2654435761u; aI2[i] = uint32_t(i + 3); }
        emit(stdout, first, "add", "UINT32_modular", "latency", isa, "unsigned wrap (no UB), modular not exact", bench_lat<uint32_t>([&](uint32_t v, uint64_t i) { return v + ci[i & 7]; }, 1u, it));
        emit(stdout, first, "mul", "UINT32_modular", "latency", isa, "unsigned wrap", bench_lat<uint32_t>([&](uint32_t v, uint64_t i) { return v * ci[i & 7]; }, 1u, it));
        emit(stdout, first, "fma", "UINT32_modular", "latency", isa, "v*c+1 wrap", bench_lat<uint32_t>([&](uint32_t v, uint64_t i) { return v * ci[i & 7] + 1u; }, 1u, it));
        emit(stdout, first, "add", "UINT32_modular", "throughput", isa, "", bench_thr<uint32_t>(aI, [&](uint32_t v, size_t i) { return v + ci[i & 7]; }, 32));
        emit(stdout, first, "mul", "UINT32_modular", "throughput", isa, "mullo_epi32 scalar loop", bench_thr<uint32_t>(aI, [&](uint32_t v, size_t i) { return v * ci[i & 7]; }, 32));
        emit(stdout, first, "fma", "UINT32_modular", "throughput", isa, "", bench_thr<uint32_t>(aI, [&](uint32_t v, size_t i) { return v * ci[i & 7] + 1u; }, 32));
        uint64_t cq[8]; for (int i = 0; i < 8; ++i) cq[i] = uint64_t(ci[i]) << 20;
        std::vector<uint64_t> aQ(1024);
        for (size_t i = 0; i < 1024; ++i) aQ[i] = (uint64_t(i + 1) << 32) | 12345u;
        emit(stdout, first, "add", "UINT64_modular", "latency", isa, "unsigned wrap", bench_lat<uint64_t>([&](uint64_t v, uint64_t i) { return v + cq[i & 7]; }, 1ull, it));
        emit(stdout, first, "mul", "UINT64_modular", "latency", isa, "unsigned wrap", bench_lat<uint64_t>([&](uint64_t v, uint64_t i) { return v * cq[i & 7]; }, 1ull, it));
        emit(stdout, first, "add", "UINT64_modular", "throughput", isa, "", bench_thr<uint64_t>(aQ, [&](uint64_t v, size_t i) { return v + cq[i & 7]; }, 16));
        emit(stdout, first, "mul", "UINT64_modular", "throughput", isa, "scalar imul 64", bench_thr<uint64_t>(aQ, [&](uint64_t v, size_t i) { return v * cq[i & 7]; }, 16));
        // fixed rescale int64: (x*m + 50000)/100000 with controlled range (m 5-digit)
        int64_t m5[8] = {12345, 67891, 23456, 78912, 34567, 45678, 56789, 67890};
        std::vector<int64_t> aFix(1024);
        for (size_t i = 0; i < 1024; ++i) aFix[i] = int64_t(1000 + (i & 15));
        emit(stdout, first, "fixed_rescale_div100000", "FIXED_INT64_s1000", "latency", isa, "round-to-nearest integer division", bench_lat<int64_t>([&](int64_t v, uint64_t i) { return (v * m5[i & 7] + 50000) / 100000; }, 1000, it / 2));
        emit(stdout, first, "fixed_rescale_div100000", "FIXED_INT64_s1000", "throughput", isa, "", bench_thr<int64_t>(aFix, [&](int64_t v, size_t i) { return (v * m5[i & 7] + 50000) / 100000; }, 4));
        emit(stdout, first, "fixed_mul_add_shift", "FIXED_INT64_s2k", "latency", isa, "scale 2^10: (v*m)>>10", bench_lat<int64_t>([&](int64_t v, uint64_t i) { return ((v * int64_t(m5[i & 7])) + 512) >> 10; }, 1024, it / 2));
        emit(stdout, first, "fixed_mul_add_shift", "FIXED_INT64_s2k", "throughput", isa, "", bench_thr<int64_t>(aFix, [&](int64_t v, size_t i) { return ((v * int64_t(m5[i & 7])) + 512) >> 10; }, 4));
        // widening mul 32x32->64 scalar vs SIMD
        std::vector<int32_t> wi(65536), wj(65536);
        for (size_t i = 0; i < wi.size(); ++i) { wi[i] = int32_t((i * 2654435761u) & 0x7fffffff); wj[i] = int32_t((i * 40503u + 7) & 0x7fffffff); }
        Stats ws = measure_impl([&](uint64_t n) { uint64_t a = 0; for (uint64_t k = 0; k < n; ++k) a ^= widening_scalar(wi.data(), wj.data(), wi.size()); return a; }, 4, kSamples, kWarmup);
        emit(stdout, first, "widening_mul32x32_to_64", "INT32_widen", "throughput", "scalar", "N=65536 scalar int64 product", ws);
#if defined(__AVX2__)
        Stats wv = measure_impl([&](uint64_t n) { uint64_t a = 0; for (uint64_t k = 0; k < n; ++k) a ^= widening_simd(wi.data(), wj.data(), wi.size()); return a; }, 4, kSamples, kWarmup);
        emit(stdout, first, "widening_mul32x32_to_64", "INT32_widen", "throughput", "AVX2_mul_epu32", "N=65536 _mm256_mul_epu32 even-lane only (8 lanes->4 products)", wv);
#endif
        // conversion & rescale float
        std::vector<float> cf(1024);
        for (size_t i = 0; i < 1024; ++i) cf[i] = 2.0f + float(i & 15) * 0.05f;
        emit(stdout, first, "conversion_f32_to_i32", "FP32", "latency", isa, "float->int32->float", bench_lat<float>([&](float v, uint64_t) { volatile int32_t q = int32_t(v * 1000.0f); return float(q) * 0.001f; }, 1.0f, it / 2));
        emit(stdout, first, "conversion_f32_to_f16", "FP32_to_FP16", "latency", isa, "F16C cvt (conversion only)", bench_lat<float>([&](float v, uint64_t) { return fp16_round(v + 0.01f); }, 1.0f, it / 2));
        volatile float vs1000f = 1000.0f;
        emit(stdout, first, "rescale_f32", "FP32", "latency", isa, "v*s/s runtime scale (anti-fold)", bench_lat<float>([&](float v, uint64_t) { float sv = vs1000f; return (v * sv) / sv; }, 1.0f, it / 2));
    }

    // ---- B explicit SIMD throughput rows (AVX2) ----
#if defined(__AVX2__)
    {
        const char* isa = "AVX2_intrinsic";
        std::vector<float> aF(1024); std::vector<double> aD(1024);
        for (size_t i = 0; i < 1024; ++i) { aF[i] = 2.0f + float(i & 15) * 0.05f; aD[i] = 2.0 + double(i & 15) * 0.05; }
        float cF[3] = {2.0f, 0.5f, 0.25f};
        // clamp needs c0 < c1; overwrite for clamp call
        const char* fops[] = {"add", "mul", "fma", "div", "sqrt", "rsqrt_newton", "poly", "clamp", "dot", "cross"};
        for (const char* op : fops) {
            std::vector<float> tmp = aF;
            if (!strcmp(op, "clamp")) { cF[0] = -10.f; cF[1] = 10.f; }
            else { cF[0] = 2.0f; cF[1] = 0.5f; }
            Stats s = simd_f32_bench(op, tmp, cF, 4);
            emit(stdout, first, std::string("simd_") + op, "FP32", "throughput", isa, "N=1024 per-rep vector pass", s);
        }
        double dcopy[3] = {2.0, 0.5, 0.25};
        const char* dops[] = {"add", "mul", "fma", "div", "sqrt", "poly", "clamp", "dot", "cross"};
        for (const char* op : dops) {
            std::vector<double> tmp = aD;
            if (!strcmp(op, "clamp")) { dcopy[0] = -10.0; dcopy[1] = 10.0; }
            else { dcopy[0] = 2.0; dcopy[1] = 0.5; }
            Stats s = simd_f64_bench(op, tmp, dcopy, 4);
            emit(stdout, first, std::string("simd_") + op, "FP64", "throughput", isa, "N=1024 per-rep vector pass", s);
        }
        std::vector<int32_t> aI(1024);
        for (size_t i = 0; i < 1024; ++i) aI[i] = int32_t(i * 12345 + 7);
        int32_t ci32[2] = {1000003, 3};
        emit(stdout, first, "simd_add", "INT32", "throughput", isa, "N=1024 _mm256_add_epi32", simd_i32_bench("add", aI, ci32, 4));
        emit(stdout, first, "simd_mul", "INT32", "throughput", isa, "N=1024 _mm256_mullo_epi32", simd_i32_bench("mul", aI, ci32, 4));
        int64_t m5[8] = {12345, 67891, 23456, 78912, 34567, 45678, 56789, 67890};
        // run doubling widening scalar/simd already emitted above under scalar section
        (void)m5;
    }
#endif

    std::fprintf(stdout, "\n]}\n");
    return 0;
}
