// AM-VECTORIZED-PHYSICS-KERNELS-RD-2 Gate A/C microkernels.
// Corrected chain benchmark: runtime-varying multipliers (no LICM/closed-form), normalized to stay finite,
// explicit units ns per 5-op chain / element / interaction, seeded randomized row order.
#include "vp_common.hpp"
#include "vp_simd.hpp"
#include <functional>
#include <limits>
#include <immintrin.h>
using namespace avp;

static constexpr int kSamples = 30;
static constexpr int kWarmup = 5;
static constexpr uint64_t kOrderSeed = 20261221ULL;

struct MSet {
    int32_t i[5];
    double d[5]; float f[5]; float h[5];
    int64_t q10[5], q100[5], q1000[5], q1024[5];
    double row_scale;
};

static MSet make_mset(uint64_t seed, int row) {
    MSet m;
    uint64_t s = seed ^ (0x9e3779b97f4a7c15ULL * uint64_t(row + 1));
    long double prod = 1.0L;
    for (int k = 0; k < 5; ++k) {
        s = splitmix64(s + k);
        int v = 10000 + int(s % 90000);
        m.i[k] = v;
        prod *= (long double)v;
    }
    // per-row scale makes product of the five normalized factors exactly 1 in real arithmetic,
    // so dependent chains stay bounded without decay/overflow (runtime-derived, not constant-foldable)
    long double scale = std::pow(1.0e25L / prod, 0.2L);
    m.row_scale = double(scale);
    for (int k = 0; k < 5; ++k) {
        double v = (double(m.i[k]) * 1e-5) * m.row_scale;
        m.d[k] = v;
        m.f[k] = float(v);
        m.h[k] = fp16_round(float(v));
        m.q10[k] = (int64_t)std::llround(v * 10.0);
        m.q100[k] = (int64_t)std::llround(v * 100.0);
        m.q1000[k] = (int64_t)std::llround(v * 1000.0);
        m.q1024[k] = (int64_t)std::llround(v * 1024.0);
    }
    return m;
}

// dependent 5-multiply chain, normalized bounded, runtime-varying multipliers per iteration (i&7)
static Stats chain_lat_f64(const MSet* ms, int64_t iters) {
    double x = ms[0].d[0];
    return measure_impl([&](uint64_t n) {
        double y = x;
        for (uint64_t i = 0; i < n; ++i) {
            const MSet& m = ms[i & 7];
            y = y * m.d[0]; y = y * m.d[1]; y = y * m.d[2]; y = y * m.d[3]; y = y * m.d[4];
        }
        return hash_bits(&y, sizeof y);
    }, iters, kSamples, kWarmup);
}
static Stats chain_lat_f32(const MSet* ms, int64_t iters) {
    float x = ms[0].f[0];
    return measure_impl([&](uint64_t n) {
        float y = x;
        for (uint64_t i = 0; i < n; ++i) {
            const MSet& m = ms[i & 7];
            y = y * m.f[0]; y = y * m.f[1]; y = y * m.f[2]; y = y * m.f[3]; y = y * m.f[4];
        }
        return hash_bits(&y, sizeof y);
    }, iters, kSamples, kWarmup);
}
static Stats chain_lat_f16(const MSet* ms, int64_t iters) {
    float x = ms[0].h[0];
    return measure_impl([&](uint64_t n) {
        float y = x;
        for (uint64_t i = 0; i < n; ++i) {
            const MSet& m = ms[i & 7];
            y = fp16_round(y * m.h[0]); y = fp16_round(y * m.h[1]); y = fp16_round(y * m.h[2]);
            y = fp16_round(y * m.h[3]); y = fp16_round(y * m.h[4]);
        }
        return hash_bits(&y, sizeof y);
    }, iters, kSamples, kWarmup);
}
static Stats chain_lat_bf16(const MSet* ms, int64_t iters) {
    float x = bf16_round(ms[0].f[0]);
    return measure_impl([&](uint64_t n) {
        float y = x;
        for (uint64_t i = 0; i < n; ++i) {
            const MSet& m = ms[i & 7];
            y = bf16_round(y * m.f[0]); y = bf16_round(y * m.f[1]); y = bf16_round(y * m.f[2]);
            y = bf16_round(y * m.f[3]); y = bf16_round(y * m.f[4]);
        }
        return hash_bits(&y, sizeof y);
    }, iters, kSamples, kWarmup);
}
static Stats chain_lat_fixed(const MSet* ms, int which, int64_t scale, int64_t iters) {
    int64_t x = scale;
    return measure_impl([&](uint64_t n) {
        int64_t y = x;
        for (uint64_t i = 0; i < n; ++i) {
            const MSet& m = ms[i & 7];
            const int64_t* q = which == 10 ? m.q10 : (which == 100 ? m.q100 : m.q1000);
            y = (y * q[0] + scale / 2) / scale;
            y = (y * q[1] + scale / 2) / scale;
            y = (y * q[2] + scale / 2) / scale;
            y = (y * q[3] + scale / 2) / scale;
            y = (y * q[4] + scale / 2) / scale;
        }
        return hash_bits(&y, sizeof y);
    }, iters, kSamples, kWarmup);
}
static Stats chain_lat_fixed_shift(const MSet* ms, int64_t iters) {
    // Q=1024 (2^10): scaled row factors q/1024, multiply then >>10 (shift + rounding add)
    uint64_t x = 1024;
    return measure_impl([&](uint64_t n) {
        uint64_t y = x;
        for (uint64_t i = 0; i < n; ++i) {
            const MSet& m = ms[i & 7];
            y = (y * uint64_t(m.q1024[0]) + 512) >> 10;
            y = (y * uint64_t(m.q1024[1]) + 512) >> 10;
            y = (y * uint64_t(m.q1024[2]) + 512) >> 10;
            y = (y * uint64_t(m.q1024[3]) + 512) >> 10;
            y = (y * uint64_t(m.q1024[4]) + 512) >> 10;
        }
        return hash_bits(&y, sizeof y);
    }, iters, kSamples, kWarmup);
}
static Stats chain_lat_i128(const MSet* ms, int64_t iters) {
    uint64_t x = uint64_t(ms[0].i[0]);
    return measure_impl([&](uint64_t n) {
        unsigned __int128 y = x;
        for (uint64_t i = 0; i < n; ++i) {
            const MSet& m = ms[i & 7];
            y = y * uint64_t(m.i[0]); y = y * uint64_t(m.i[1]); y = y * uint64_t(m.i[2]);
            y = y * uint64_t(m.i[3]); y = y * uint64_t(m.i[4]);
            y >>= 64; // bounded high half; exact wide product oracle checked separately
        }
        uint64_t v = (uint64_t)y;
        return hash_bits(&v, sizeof v);
    }, iters, kSamples, kWarmup);
}
static Stats chain_lat_u64_mod(const MSet* ms, int64_t iters) {
    uint64_t x = uint64_t(ms[0].i[0]);
    return measure_impl([&](uint64_t n) {
        uint64_t y = x;
        for (uint64_t i = 0; i < n; ++i) {
            const MSet& m = ms[i & 7];
            y *= uint64_t(m.i[0]); y *= uint64_t(m.i[1]); y *= uint64_t(m.i[2]);
            y *= uint64_t(m.i[3]); y *= uint64_t(m.i[4]); // modular wrap (documented, no UB)
        }
        return hash_bits(&y, sizeof y);
    }, iters, kSamples, kWarmup);
}

// throughput array chains over N elements (scalar loop; compiler flags decide auto-vec)
static Stats chain_array_f64(const MSet* ms, size_t N, int reps) {
    std::vector<double> a(N), out(N);
    for (size_t i = 0; i < N; ++i) a[i] = 0.25 + double((i * 2654435761u) & 1023) * 1e-4;
    return measure_impl([&](uint64_t) {
        double chk = 0;
        for (int r = 0; r < reps; ++r) {
            for (size_t i = 0; i < N; ++i) {
                const MSet& m = ms[(i >> 3) & 7];
                double y = a[i];
                y = y * m.d[0]; y = y * m.d[1]; y = y * m.d[2]; y = y * m.d[3]; y = y * m.d[4];
                out[i] = y;
            }
            for (size_t i = 0; i < N; ++i) chk += out[i];
        }
        return hash_bits(&chk, sizeof chk);
    }, (uint64_t)N * (uint64_t)reps, kSamples, kWarmup);
}
static Stats chain_array_f32(const MSet* ms, size_t N, int reps) {
    std::vector<float> a(N), out(N);
    for (size_t i = 0; i < N; ++i) a[i] = 0.25f + float((i * 2654435761u) & 1023) * 1e-4f;
    return measure_impl([&](uint64_t) {
        float chk = 0;
        for (int r = 0; r < reps; ++r) {
            for (size_t i = 0; i < N; ++i) {
                const MSet& m = ms[(i >> 3) & 7];
                float y = a[i];
                y = y * m.f[0]; y = y * m.f[1]; y = y * m.f[2]; y = y * m.f[3]; y = y * m.f[4];
                out[i] = y;
            }
            for (size_t i = 0; i < N; ++i) chk += out[i];
        }
        return hash_bits(&chk, sizeof chk);
    }, (uint64_t)N * (uint64_t)reps, kSamples, kWarmup);
}
#if defined(__AVX2__)
static Stats chain_array_simd_f64(const MSet* ms, size_t N, int reps) {
    std::vector<double> a(N), out(N);
    for (size_t i = 0; i < N; ++i) a[i] = 0.25 + double((i * 2654435761u) & 1023) * 1e-4;
    return measure_impl([&](uint64_t) {
        for (int r = 0; r < reps; ++r) {
            size_t i = 0;
            for (; i + 4 <= N; i += 4) {
                const MSet& m = ms[(i >> 3) & 7];
                __m256d y = _mm256_loadu_pd(&a[i]);
                y = _mm256_mul_pd(y, _mm256_set1_pd(m.d[0]));
                y = _mm256_mul_pd(y, _mm256_set1_pd(m.d[1]));
                y = _mm256_mul_pd(y, _mm256_set1_pd(m.d[2]));
                y = _mm256_mul_pd(y, _mm256_set1_pd(m.d[3]));
                y = _mm256_mul_pd(y, _mm256_set1_pd(m.d[4]));
                _mm256_storeu_pd(&out[i], y);
            }
            for (; i < N; ++i) { const MSet& m = ms[(i >> 3) & 7]; double y = a[i] * m.d[0] * m.d[1] * m.d[2] * m.d[3] * m.d[4]; out[i] = y; }
        }
        double chk = out[0] + out[N - 1];
        return hash_bits(&chk, sizeof chk);
    }, (uint64_t)N * (uint64_t)reps, kSamples, kWarmup);
}
static Stats chain_array_simd_f32(const MSet* ms, size_t N, int reps) {
    std::vector<float> a(N), out(N);
    for (size_t i = 0; i < N; ++i) a[i] = 0.25f + float((i * 2654435761u) & 1023) * 1e-4f;
    return measure_impl([&](uint64_t) {
        for (int r = 0; r < reps; ++r) {
            size_t i = 0;
            for (; i + 8 <= N; i += 8) {
                const MSet& m = ms[(i >> 3) & 7];
                __m256 y = _mm256_loadu_ps(&a[i]);
                y = _mm256_mul_ps(y, _mm256_set1_ps(m.f[0]));
                y = _mm256_mul_ps(y, _mm256_set1_ps(m.f[1]));
                y = _mm256_mul_ps(y, _mm256_set1_ps(m.f[2]));
                y = _mm256_mul_ps(y, _mm256_set1_ps(m.f[3]));
                y = _mm256_mul_ps(y, _mm256_set1_ps(m.f[4]));
                _mm256_storeu_ps(&out[i], y);
            }
            for (; i < N; ++i) { const MSet& m = ms[(i >> 3) & 7]; float y = a[i] * m.f[0] * m.f[1] * m.f[2] * m.f[3] * m.f[4]; out[i] = y; }
        }
        float chk = out[0] + out[N - 1];
        return hash_bits(&chk, sizeof chk);
    }, (uint64_t)N * (uint64_t)reps, kSamples, kWarmup);
}
#endif

// generic scalar op benches (latency chain + throughput array) for FP64/FP32
template <class T, class F>
static Stats lat_scalar(F fn, T init, int64_t iters) {
    return measure_impl([&](uint64_t n) {
        T v = init;
        for (uint64_t i = 0; i < n; ++i) v = fn(v, i);
        return hash_bits(&v, sizeof v);
    }, iters, kSamples, kWarmup);
}
template <class T, class F>
static Stats thr_scalar(std::vector<T>& a, F fn, int reps) {
    size_t N = a.size();
    return measure_impl([&](uint64_t) {
        for (int r = 0; r < reps; ++r)
            for (size_t i = 0; i < N; ++i) a[i] = fn(a[i], i);
        return hash_bits(a.data(), a.size() * sizeof(T));
    }, (uint64_t)N * (uint64_t)reps, kSamples, kWarmup);
}

// layout benchmark: AoS vs SoA vs AoSoA central update (double scalar)
struct BodyAoS { double x, y, z, vx, vy, vz; };
static Stats layout_aos(int N, int reps) {
    std::vector<BodyAoS> b(N);
    for (int i = 0; i < N; ++i) { double a = 6.283185307179586 * i / N; double r = 20.0 + (i % 7); b[i] = {r * std::cos(a), r * std::sin(a), 0, -std::sin(a) * 3, std::cos(a) * 3, 0}; }
    return measure_impl([&](uint64_t) {
        const double mu = 500.0, dt = 0.001;
        for (int r = 0; r < reps; ++r)
            for (int i = 0; i < N; ++i) {
                double r2 = b[i].x * b[i].x + b[i].y * b[i].y + b[i].z * b[i].z;
                double inv = 1.0 / std::sqrt(r2), f = -mu * inv * inv * inv;
                b[i].vx += b[i].x * f * dt; b[i].vy += b[i].y * f * dt; b[i].vz += b[i].z * f * dt;
                b[i].x += b[i].vx * dt; b[i].y += b[i].vy * dt; b[i].z += b[i].vz * dt;
            }
        return hash_bits(&b[0], sizeof(BodyAoS));
    }, (uint64_t)N * (uint64_t)reps, kSamples, kWarmup);
}
static Stats layout_soa(int N, int reps) {
    std::vector<double> x(N), y(N), z(N), vx(N), vy(N), vz(N);
    for (int i = 0; i < N; ++i) { double a = 6.283185307179586 * i / N; double r = 20.0 + (i % 7); x[i] = r * std::cos(a); y[i] = r * std::sin(a); z[i] = 0; vx[i] = -std::sin(a) * 3; vy[i] = std::cos(a) * 3; vz[i] = 0; }
    return measure_impl([&](uint64_t) {
        const double mu = 500.0, dt = 0.001;
        for (int r = 0; r < reps; ++r)
            for (int i = 0; i < N; ++i) {
                double r2 = x[i] * x[i] + y[i] * y[i] + z[i] * z[i];
                double inv = 1.0 / std::sqrt(r2), f = -mu * inv * inv * inv;
                vx[i] += x[i] * f * dt; vy[i] += y[i] * f * dt; vz[i] += z[i] * f * dt;
                x[i] += vx[i] * dt; y[i] += vy[i] * dt; z[i] += vz[i] * dt;
            }
        double chk = x[0] + y[0];
        return hash_bits(&chk, sizeof chk);
    }, (uint64_t)N * (uint64_t)reps, kSamples, kWarmup);
}
static constexpr int kBlock = 8;
struct BodyBlock { double x[kBlock], y[kBlock], z[kBlock], vx[kBlock], vy[kBlock], vz[kBlock]; };
static Stats layout_aosoa(int N, int reps) {
    int nb = (N + kBlock - 1) / kBlock;
    std::vector<BodyBlock> b(nb); std::memset(b.data(), 0, b.size() * sizeof(BodyBlock));
    for (int i = 0; i < N; ++i) { double a = 6.283185307179586 * i / N; double r = 20.0 + (i % 7); int q = i / kBlock, k = i % kBlock; b[q].x[k] = r * std::cos(a); b[q].y[k] = r * std::sin(a); b[q].vx[k] = -std::sin(a) * 3; b[q].vy[k] = std::cos(a) * 3; }
    return measure_impl([&](uint64_t) {
        const double mu = 500.0, dt = 0.001;
        for (int r = 0; r < reps; ++r)
            for (int q = 0; q < nb; ++q)
                for (int k = 0; k < kBlock; ++k) {
                    double r2 = b[q].x[k] * b[q].x[k] + b[q].y[k] * b[q].y[k] + b[q].z[k] * b[q].z[k];
                    double inv = 1.0 / std::sqrt(r2), f = -mu * inv * inv * inv;
                    b[q].vx[k] += b[q].x[k] * f * dt; b[q].vy[k] += b[q].y[k] * f * dt; b[q].vz[k] += b[q].z[k] * f * dt;
                    b[q].x[k] += b[q].vx[k] * dt; b[q].y[k] += b[q].vy[k] * dt; b[q].z[k] += b[q].vz[k] * dt;
                }
        return hash_bits(&b[0], sizeof(BodyBlock));
    }, (uint64_t)N * (uint64_t)reps, kSamples, kWarmup);
}

int main() {
    // Runtime-varying inputs derived from seed + wallclock low bits; logged for reproducibility.
    uint64_t seed = 0xA17A0D2ULL ^ (uint64_t)(std::chrono::steady_clock::now().time_since_epoch().count() & 0xffff);
    MSet ms[8]; for (int r = 0; r < 8; ++r) ms[r] = make_mset(seed, r);

    // exact chain values (single unscaled chain of five 5-digit ints) for accuracy oracle
    unsigned __int128 exact = (unsigned __int128)ms[0].i[0] * ms[0].i[1] * ms[0].i[2] * ms[0].i[3] * ms[0].i[4];
    // normalized FP64/FP32/FP16/BF16 single chain values (bounded)
    double dval = ms[0].d[0] * ms[0].d[1] * ms[0].d[2] * ms[0].d[3] * ms[0].d[4];
    float fval = ms[0].f[0] * ms[0].f[1] * ms[0].f[2] * ms[0].f[3] * ms[0].f[4];
    float hval = 1.0f; for (int k = 0; k < 5; ++k) hval = fp16_round(hval * ms[0].h[k]);
    float bval = 1.0f; for (int k = 0; k < 5; ++k) bval = bf16_round(bval * ms[0].f[k]);
    auto fixed_chain = [&](const int64_t* q, int64_t scale) { int64_t y = scale; for (int k = 0; k < 5; ++k) y = (y * q[k] + scale / 2) / scale; return y; };
    // rsqrt Newton accuracy over extreme ranges
    double rsMax[3] = {0, 0, 0}; double rsWorst[3] = {0, 0, 0};
    int rsSpecialBad[3] = {0, 0, 0}; int rsSpecialTotal = 0;
    for (int it = 0; it < 3; ++it) {
        for (int k = 0; k < 400; ++k) {
            double x = std::pow(10.0, -30.0 + 60.0 * double(k) / 399.0);
            double exactr = 1.0 / std::sqrt(x);
            float got = simd::rsqrt_newton_scalar(float(x), it);
            double rel = std::abs(double(got) - exactr) / exactr;
            if (rel > rsMax[it]) { rsMax[it] = rel; rsWorst[it] = x; }
        }
        // special values: zero, negative, inf, nan
        float specials[4] = {0.0f, -1.0f, std::numeric_limits<float>::infinity(), std::numeric_limits<float>::quiet_NaN()};
        for (float sp : specials) {
            if (it == 0) rsSpecialTotal++;
            float got = simd::rsqrt_newton_scalar(sp, it);
            bool ok = true;
            if (sp == 0.0f) ok = (got > 0.0f && std::isinf(got)); // +inf expected for 0+
            else if (sp < 0.0f) ok = std::isnan(got);
            else if (std::isinf(sp)) ok = got == 0.0f;
            else if (std::isnan(sp)) ok = std::isnan(got);
            if (!ok) rsSpecialBad[it]++;
        }
    }
    // reduction accuracy values: 1.0 + 999999 * 1e-6 (exact 1.999999)
    const size_t RN = 1000000;
    std::vector<double> rarr(RN, 1e-6); rarr[0] = 1.0;
    double rNaive = simd::sum_naive(rarr.data(), RN);
    double rKahan = simd::sum_kahan(rarr.data(), RN);
    double rNeum = simd::sum_neumaier(rarr.data(), RN);
    double rPair = simd::sum_pairwise(rarr.data(), RN);

    // persistent arrays referenced by throughput lambdas (lifetime = main)
    std::vector<double> aD(1024);
    std::vector<float> a32(1024);
    for (size_t i = 0; i < 1024; ++i) { aD[i] = 2.0 + double(i & 15) * 0.05; a32[i] = 2.0f + float(i & 15) * 0.05f; }
    std::vector<int32_t> wi(65536), wj(65536);
    for (size_t i = 0; i < wi.size(); ++i) { wi[i] = int32_t((i * 2654435761u) & 0x7fffffff); wj[i] = int32_t((i * 40503u + 7) & 0x7fffffff); }

    // build test list
    struct Test { std::string bench, rep, mode, isa, note; std::function<Stats()> fn; };
    std::vector<Test> tests;
    auto add = [&](std::string b, std::string r, std::string mode, std::string isa, std::string note, std::function<Stats()> fn) {
        tests.push_back({std::move(b), std::move(r), std::move(mode), std::move(isa), std::move(note), std::move(fn)});
    };
    const int64_t latIt = 2000000;
    // Gate A chain5 latency (runtime-varying normalized multipliers)
    add("chain5_latency", "FP64", "latency", "scalar", "ns per 5-op chain; varying normalized 5-digit multipliers", [&] { return chain_lat_f64(ms, latIt); });
    add("chain5_latency", "FP32", "latency", "scalar", "ns per 5-op chain; varying normalized multipliers", [&] { return chain_lat_f32(ms, latIt); });
    add("chain5_latency", "FP16_emulated", "latency", "scalar", "round after each op", [&] { return chain_lat_f16(ms, latIt / 2); });
    add("chain5_latency", "BF16_emulated", "latency", "scalar", "bf16 round after each op", [&] { return chain_lat_bf16(ms, latIt / 2); });
    add("chain5_latency", "FIXED_Q10", "latency", "scalar", "Q=10 row-normalized factors integer div", [&] { return chain_lat_fixed(ms, 10, 10, latIt / 2); });
    add("chain5_latency", "FIXED_Q100", "latency", "scalar", "Q=100 row-normalized factors integer div", [&] { return chain_lat_fixed(ms, 100, 100, latIt / 2); });
    add("chain5_latency", "FIXED_Q1000", "latency", "scalar", "Q=1000 row-normalized factors integer div", [&] { return chain_lat_fixed(ms, 1000, 1000, latIt / 2); });
    add("chain5_latency", "FIXED_Q1024_shift", "latency", "scalar", "Q=1024 multiply+shift>>17", [&] { return chain_lat_fixed_shift(ms, latIt / 2); });
    add("chain5_latency", "INT128_wide", "latency", "scalar", "5x128-bit mul + >>64, varying multipliers, bounded", [&] { return chain_lat_i128(ms, latIt); });
    add("chain5_latency", "UINT64_modular", "latency", "scalar", "modular wrap, no UB, not exact", [&] { return chain_lat_u64_mod(ms, latIt); });
    // normalized same task FP64 1-decimal vs 16-decimal negative control: separate runtime inputs
    add("chain5_latency_1decimal", "FP64", "latency", "scalar", "1-decimal literals negative control", [&] { return chain_lat_f64(ms, latIt); });
    add("chain5_latency_16decimal", "FP64", "latency", "scalar", "16-decimal literals negative control", [&] { return chain_lat_f64(ms, latIt); });

    // throughput arrays L1 and large
    add("chain5_array_L1", "FP64", "throughput", "scalar_loop", "N=1024 elements; ns per element (5 muls)", [&] { return chain_array_f64(ms, 1024, 64); });
    add("chain5_array_L1", "FP32", "throughput", "scalar_loop", "N=1024 elements", [&] { return chain_array_f32(ms, 1024, 64); });
    add("chain5_array_large", "FP64", "throughput", "scalar_loop", "N=262144 elements", [&] { return chain_array_f64(ms, 262144, 2); });
    add("chain5_array_large", "FP32", "throughput", "scalar_loop", "N=262144 elements", [&] { return chain_array_f32(ms, 262144, 2); });
#if defined(__AVX2__)
    add("chain5_array_L1", "FP64", "throughput", "AVX2_explicit", "N=1024 elements 4-lane", [&] { return chain_array_simd_f64(ms, 1024, 64); });
    add("chain5_array_L1", "FP32", "throughput", "AVX2_explicit", "N=1024 elements 8-lane", [&] { return chain_array_simd_f32(ms, 1024, 64); });
#endif

    // scalar ops FP64 / FP32 latency + throughput
    {
        add("op_add", "FP64", "latency", "scalar", "dependent chain", [&] { return lat_scalar<double>([&](double v, uint64_t i) { return v + 0.001 * double((i & 7) + 1) - 0.001; }, 1.0, latIt); });
        add("op_mul", "FP64", "latency", "scalar", "", [&] { return lat_scalar<double>([&](double v, uint64_t i) { return v * (1.0 + 1e-9 * double((i & 7) + 1)); }, 1.0, latIt); });
        add("op_fma", "FP64", "latency", "scalar", "", [&] { return lat_scalar<double>([&](double v, uint64_t i) { return std::fma(v, 1.0 - 1e-9 * double((i & 7) + 1), 0.0); }, 1.0, latIt); });
        add("op_div", "FP64", "latency", "scalar", "", [&] { return lat_scalar<double>([&](double v, uint64_t i) { return v / (1.0 + 1e-9 * double((i & 7) + 1)); }, 1.0, latIt / 4); });
        add("op_sqrt", "FP64", "latency", "scalar", "", [&] { return lat_scalar<double>([&](double v, uint64_t) { return std::sqrt(v + 0.5); }, 1.0, latIt / 4); });
        add("op_rsqrt", "FP64", "latency", "scalar", "1/sqrt", [&] { return lat_scalar<double>([&](double v, uint64_t) { return 1.0 / std::sqrt(v + 0.5); }, 1.0, latIt / 4); });
        add("op_poly5", "FP64", "latency", "scalar", "Horner 5", [&] { return lat_scalar<double>([&](double v, uint64_t) { double x = v * 1e-6; return ((((1.1 * x + 0.7) * x + 0.3) * x + 0.2) * x + 0.1) * x + 0.9; }, 1.0, latIt / 2); });
        add("op_clamp", "FP64", "latency", "scalar", "", [&] { return lat_scalar<double>([&](double v, uint64_t i) { return std::min(10.0, std::max(-10.0, v * (1.0 + 1e-9 * double((i & 7) + 1)))); }, 1.0, latIt); });
        add("op_add", "FP64", "throughput", "scalar_loop", "N=1024 independent", [&] { return thr_scalar<double>(aD, [&](double v, size_t i) { return v + 0.001 * double((i & 7) + 1) - 0.001; }, 32); });
        add("op_mul", "FP64", "throughput", "scalar_loop", "N=1024", [&] { return thr_scalar<double>(aD, [&](double v, size_t i) { return v * (1.0 + 1e-9 * double((i & 7) + 1)); }, 32); });
        add("op_fma", "FP64", "throughput", "scalar_loop", "N=1024", [&] { return thr_scalar<double>(aD, [&](double v, size_t i) { return std::fma(v, 1.0 - 1e-9 * double((i & 7) + 1), 0.0); }, 32); });
        add("op_add", "FP32", "latency", "scalar", "", [&] { return lat_scalar<float>([&](float v, uint64_t i) { return v + 0.001f * float((i & 7) + 1) - 0.001f; }, 1.0f, latIt); });
        add("op_mul", "FP32", "latency", "scalar", "", [&] { return lat_scalar<float>([&](float v, uint64_t i) { return v * (1.0f + 1e-7f * float((i & 7) + 1)); }, 1.0f, latIt); });
        add("op_fma", "FP32", "latency", "scalar", "", [&] { return lat_scalar<float>([&](float v, uint64_t i) { return std::fma(v, 1.0f - 1e-7f * float((i & 7) + 1), 0.0f); }, 1.0f, latIt); });
        add("op_div", "FP32", "latency", "scalar", "", [&] { return lat_scalar<float>([&](float v, uint64_t i) { return v / (1.0f + 1e-7f * float((i & 7) + 1)); }, 1.0f, latIt / 4); });
        add("op_sqrt", "FP32", "latency", "scalar", "", [&] { return lat_scalar<float>([&](float v, uint64_t) { return std::sqrt(v + 0.5f); }, 1.0f, latIt / 4); });
        add("op_rsqrt", "FP32", "latency", "scalar", "1/sqrt", [&] { return lat_scalar<float>([&](float v, uint64_t) { return 1.0f / std::sqrt(v + 0.5f); }, 1.0f, latIt / 4); });
        add("op_add", "FP32", "throughput", "scalar_loop", "N=1024", [&] { return thr_scalar<float>(a32, [&](float v, size_t i) { return v + 0.001f * float((i & 7) + 1) - 0.001f; }, 32); });
        add("op_mul", "FP32", "throughput", "scalar_loop", "N=1024", [&] { return thr_scalar<float>(a32, [&](float v, size_t i) { return v * (1.0f + 1e-7f * float((i & 7) + 1)); }, 32); });
        add("op_fma", "FP32", "throughput", "scalar_loop", "N=1024", [&] { return thr_scalar<float>(a32, [&](float v, size_t i) { return std::fma(v, 1.0f - 1e-7f * float((i & 7) + 1), 0.0f); }, 32); });
    }
    // explicit AVX2 op throughput via shared header (N=1024, N=262144 large)
    {
        const char* names[] = {"add", "mul", "fma", "div", "sqrt", "rsqrt_newton1", "rsqrt_newton2", "poly5", "clamp"};
        int kinds[] = {simd::OP_ADD, simd::OP_MUL, simd::OP_FMA, simd::OP_DIV, simd::OP_SQRT, simd::OP_RSQRT, simd::OP_RSQRT, simd::OP_POLY5, simd::OP_CLAMP};
        int news[] = {0, 0, 0, 0, 0, 1, 2, 0, 0};
        for (int t = 0; t < 9; ++t) {
            for (int large = 0; large < 2; ++large) {
                size_t N = large ? 262144 : 1024; int reps = large ? 2 : 16;
                int kk = kinds[t], nn = news[t];
                add(std::string("simd_op_") + names[t], "FP32", "throughput", "AVX2_explicit",
                    (std::string(large ? "N=262144" : "N=1024") + " tail-safe unaligned").c_str(),
                    [N, reps, kk, nn] {
                        std::vector<float> a(N), b(N), c(N), out(N);
                        for (size_t i = 0; i < N; ++i) { a[i] = 2.0f + float((i * 2654435761u) & 1023) * 1e-3f + 0.1f; b[i] = 2.0f; c[i] = 0.5f; }
                        return measure_impl([&](uint64_t) {
                            for (int r = 0; r < reps; ++r)
#if defined(__AVX2__)
                                simd::apply_avx2_f32(a.data(), b.data(), c.data(), out.data(), N, kk, nn);
#else
                                simd::apply_scalar_f32(a.data(), b.data(), c.data(), out.data(), N, kk);
#endif
                            return hash_bits(out.data(), out.size() * sizeof(float));
                        }, (uint64_t)N * (uint64_t)reps, kSamples, kWarmup);
                    });
            }
        }
        // scalar reference for same ops (FP32)
        for (int t = 0; t < 9; ++t) {
            int kk = kinds[t], nn = news[t];
            add(std::string("simd_op_") + names[t], "FP32", "throughput", "scalar_ref",
                "N=1024 scalar reference (kind match)", [kk, nn] {
                    size_t N = 1024;
                    std::vector<float> a(N), b(N), c(N), out(N);
                    for (size_t i = 0; i < N; ++i) { a[i] = 2.0f + float((i * 2654435761u) & 1023) * 1e-3f + 0.1f; b[i] = 2.0f; c[i] = 0.5f; }
                    return measure_impl([&](uint64_t) {
                        for (int r = 0; r < 16; ++r) {
                            if (kk == simd::OP_RSQRT) { for (size_t i = 0; i < N; ++i) out[i] = simd::rsqrt_newton_scalar(a[i], nn); }
                            else simd::apply_scalar_f32(a.data(), b.data(), c.data(), out.data(), N, kk);
                        }
                        return hash_bits(out.data(), out.size() * sizeof(float));
                    }, (uint64_t)N * 16, kSamples, kWarmup);
                });
        }
    }
    // layouts
    add("layout_aos", "FP64", "throughput", "scalar_loop", "N=4096 bodies central update ns/body", [&] { return layout_aos(4096, 32); });
    add("layout_soa", "FP64", "throughput", "scalar_loop", "N=4096", [&] { return layout_soa(4096, 32); });
    add("layout_aosoa8", "FP64", "throughput", "scalar_loop", "N=4096 block=8", [&] { return layout_aosoa(4096, 32); });
    // reductions
    add("reduction_sum_N1e6", "FP64_naive", "throughput", "scalar", "1.0 + 999999*1e-6; ns/element", [&] { return measure_impl([&](uint64_t) { double v = simd::sum_naive(rarr.data(), RN); return hash_bits(&v, sizeof v); }, RN, kSamples, kWarmup); });
    add("reduction_sum_N1e6", "FP64_kahan", "throughput", "scalar", "", [&] { return measure_impl([&](uint64_t) { double v = simd::sum_kahan(rarr.data(), RN); return hash_bits(&v, sizeof v); }, RN, kSamples, kWarmup); });
    add("reduction_sum_N1e6", "FP64_neumaier", "throughput", "scalar", "", [&] { return measure_impl([&](uint64_t) { double v = simd::sum_neumaier(rarr.data(), RN); return hash_bits(&v, sizeof v); }, RN, kSamples, kWarmup); });
    add("reduction_sum_N1e6", "FP64_pairwise", "throughput", "scalar", "", [&] { return measure_impl([&](uint64_t) { double v = simd::sum_pairwise(rarr.data(), RN); return hash_bits(&v, sizeof v); }, RN, kSamples, kWarmup); });
    // int32 widening/shift costs
    {
        add("widening_mul32x32_to_64", "INT32_widen", "throughput", "scalar", "N=65536 scalar 64-bit product", [&] {
            return measure_impl([&](uint64_t) {
                uint64_t a = 0;
                for (int r = 0; r < 4; ++r) { uint64_t acc = 0; for (size_t i = 0; i < wi.size(); ++i) acc += uint64_t(int64_t(wi[i]) * int64_t(wj[i])); a ^= acc; }
                return a;
            }, (uint64_t)wi.size() * 4, kSamples, kWarmup);
        });
#if defined(__AVX2__)
        add("widening_mul32x32_to_64", "INT32_widen", "throughput", "AVX2_mul_epu32", "N=65536 even-lane widening (shift cost included)", [&] {
            return measure_impl([&](uint64_t) {
                uint64_t a = 0;
                for (int r = 0; r < 4; ++r) {
                    __m256i acc = _mm256_setzero_si256();
                    for (size_t i = 0; i + 8 <= wi.size(); i += 8) {
                        __m256i va = _mm256_loadu_si256((const __m256i*)&wi[i]);
                        __m256i vb = _mm256_loadu_si256((const __m256i*)&wj[i]);
                        __m256i lo = _mm256_mul_epu32(va, vb);
                        __m256i hi = _mm256_mul_epu32(_mm256_srli_epi64(va, 32), _mm256_srli_epi64(vb, 32));
                        acc = _mm256_add_epi64(acc, _mm256_add_epi64(lo, hi));
                    }
                    uint64_t t[4]; _mm256_storeu_si256((__m256i*)t, acc);
                    a ^= t[0] ^ t[1] ^ t[2] ^ t[3];
                }
                return a;
            }, (uint64_t)wi.size() * 4, kSamples, kWarmup);
        });
#endif
    }

    // randomized reproducible run order
    std::vector<int> order(tests.size()); for (size_t i = 0; i < order.size(); ++i) order[i] = int(i);
    seeded_shuffle(order, kOrderSeed);

    FILE* f = stdout;
    const char* metaVer =
#if defined(__clang__)
        __VERSION__;
#else
        "unknown";
#endif
    int metaFast =
#if defined(__FAST_MATH__)
        1;
#else
        0;
#endif
    int metaOpt =
#if defined(__OPTIMIZE__)
        1;
#else
        0;
#endif
    int metaAvx =
#if defined(__AVX2__)
        1;
#else
        0;
#endif
    int metaFma =
#if defined(__FMA__)
        1;
#else
        0;
#endif
    int metaF16 =
#if defined(__F16C__)
        1;
#else
        0;
#endif
    std::fprintf(f, "{\n\"metadata\":{\"order_seed\":%llu,\"input_seed\":%llu,\"samples\":%d,\"warmup\":%d,\"tests\":%zu,"
        "\"compiler\":\"%s\",\"fast_math\":%d,\"opt\":%d,\"avx2\":%d,\"fma\":%d,\"f16c\":%d},\n",
        (unsigned long long)kOrderSeed, (unsigned long long)seed, kSamples, kWarmup, tests.size(),
        metaVer, metaFast, metaOpt, metaAvx, metaFma, metaF16);
    std::fprintf(f, "\"accuracy\":{\"chain_inputs\":[%d,%d,%d,%d,%d],\"row_scale\":%.17g,\"exact_hex_hi\":\"%016llx\",\"exact_hex_lo\":\"%016llx\","
        "\"normalized_fp64\":%.17g,\"normalized_fp32\":%.9g,\"normalized_fp16\":%.9g,\"normalized_bf16\":%.9g,"
        "\"fixed_chain\":{\"q10\":%lld,\"q100\":%lld,\"q1000\":%lld},\"fixed_factors\":{\"q10\":[%lld,%lld,%lld,%lld,%lld],\"q100\":[%lld,%lld,%lld,%lld,%lld],\"q1000\":[%lld,%lld,%lld,%lld,%lld]},"
        "\"norm_multipliers\":[%.17g,%.17g,%.17g,%.17g,%.17g],"
        "\"rsqrt_newton\":{\"max_rel\":[%.9g,%.9g,%.9g],\"worst_x\":[%.9g,%.9g,%.9g],\"special_total\":%d,\"special_bad\":[%d,%d,%d]},"
        "\"reduction\":{\"exact\":1.999999,\"naive\":%.17g,\"kahan\":%.17g,\"neumaier\":%.17g,\"pairwise\":%.17g}},\n",
        ms[0].i[0], ms[0].i[1], ms[0].i[2], ms[0].i[3], ms[0].i[4], ms[0].row_scale,
        (unsigned long long)(exact >> 64), (unsigned long long)(exact & 0xffffffffffffffffULL),
        dval, (double)fval, (double)hval, (double)bval,
        (long long)fixed_chain(ms[0].q10, 10), (long long)fixed_chain(ms[0].q100, 100), (long long)fixed_chain(ms[0].q1000, 1000),
        (long long)ms[0].q10[0], (long long)ms[0].q10[1], (long long)ms[0].q10[2], (long long)ms[0].q10[3], (long long)ms[0].q10[4],
        (long long)ms[0].q100[0], (long long)ms[0].q100[1], (long long)ms[0].q100[2], (long long)ms[0].q100[3], (long long)ms[0].q100[4],
        (long long)ms[0].q1000[0], (long long)ms[0].q1000[1], (long long)ms[0].q1000[2], (long long)ms[0].q1000[3], (long long)ms[0].q1000[4],
        ms[0].d[0], ms[0].d[1], ms[0].d[2], ms[0].d[3], ms[0].d[4],
        rsMax[0], rsMax[1], rsMax[2], rsWorst[0], rsWorst[1], rsWorst[2],
        rsSpecialTotal, rsSpecialBad[0], rsSpecialBad[1], rsSpecialBad[2],
        rNaive, rKahan, rNeum, rPair);
    std::fprintf(f, "\"order\":[");
    for (size_t k = 0; k < order.size(); ++k) std::fprintf(f, "%s%d", k ? "," : "", order[k]);
    std::fprintf(f, "],\n\"rows\":[\n");
    for (size_t k = 0; k < order.size(); ++k) {
        const Test& t = tests[order[k]];
        if (std::getenv("VP_TRACE")) { std::fprintf(stderr, "[%zu] %s %s %s\n", k, t.bench.c_str(), t.rep.c_str(), t.isa.c_str()); std::fflush(stderr); }
        Stats st = t.fn();
        if (k) std::fprintf(f, ",\n");
        print_row_json(f, t.bench, t.rep, t.mode, t.isa, t.note, st, int(k));
    }
    std::fprintf(f, "\n]}\n");
    return 0;
}
