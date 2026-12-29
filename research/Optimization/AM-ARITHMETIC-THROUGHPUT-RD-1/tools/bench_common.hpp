// AM-ARITHMETIC-THROUGHPUT-RD-1 offline benchmark common helpers.
// Header-only; CPU timings via steady_clock + TSC cycles; runtime-seeded inputs.
#pragma once
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#if defined(_MSC_VER) || defined(__x86_64__) || defined(_M_X64)
#include <intrin.h>
#include <immintrin.h>
#endif

namespace aatrd {

static volatile uint64_t g_sink = 0;

inline uint64_t rdtsc_now() {
#if defined(_MSC_VER) || defined(_M_X64)
    return __rdtsc();
#else
    return 0;
#endif
}

inline uint64_t splitmix64(uint64_t x) {
    x += 0x9e3779b97f4a7c15ULL;
    x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ULL;
    x = (x ^ (x >> 27)) * 0x94d049bb133111ebULL;
    return x ^ (x >> 31);
}

inline double percentile(std::vector<double> v, double p) {
    if (v.empty()) return 0.0;
    std::sort(v.begin(), v.end());
    double idx = p * double(v.size() - 1);
    size_t lo = size_t(std::floor(idx));
    size_t hi = size_t(std::ceil(idx));
    double t = idx - double(lo);
    return v[lo] * (1.0 - t) + v[hi] * t;
}

struct Stats {
    double p50 = 0, p95 = 0, minv = 0, maxv = 0, mean = 0;
    double ns_per_op = 0, ops_per_s = 0, cycles_per_op = 0;
    int samples = 0;
    uint64_t ops_per_sample = 0;
    uint64_t checksum = 0;
};

// fn(iters) performs iters logical operations and returns a checksum value.
template <class F>
Stats measure_impl(F&& fn, uint64_t iters_per_sample, int samples, int warmup) {
    Stats s;
    s.samples = samples;
    s.ops_per_sample = iters_per_sample;
    // warmup
    uint64_t chk = 0;
    for (int w = 0; w < warmup; ++w) chk = splitmix64(chk ^ fn(iters_per_sample));
    g_sink ^= chk;
    std::vector<double> ns;
    ns.reserve(samples);
    for (int i = 0; i < samples; ++i) {
        auto t0 = std::chrono::steady_clock::now();
        uint64_t tsc0 = rdtsc_now();
        uint64_t c = fn(iters_per_sample);
        uint64_t tsc1 = rdtsc_now();
        auto t1 = std::chrono::steady_clock::now();
        double dt = std::chrono::duration<double, std::nano>(t1 - t0).count();
        chk = splitmix64(chk ^ c);
        ns.push_back(dt);
        s.checksum = splitmix64(s.checksum ^ c);
        if (samples > 0) {
            double cyc = double(tsc1 - tsc0);
            s.cycles_per_op += cyc / double(iters_per_sample);
        }
    }
    g_sink ^= chk;
    s.p50 = percentile(ns, 0.50);
    s.p95 = percentile(ns, 0.95);
    s.minv = percentile(ns, 0.0);
    s.maxv = percentile(ns, 1.0);
    double sum = 0;
    for (double x : ns) sum += x;
    s.mean = sum / double(ns.size());
    s.ns_per_op = s.p50 / double(iters_per_sample);
    s.ops_per_s = s.ns_per_op > 0 ? 1e9 / s.ns_per_op : 0.0;
    s.cycles_per_op /= double(samples);
    return s;
}

// Emulated IEEE binary16 rounding (round-to-nearest-even) via F16C when available,
// otherwise software; arithmetic rounds after every op. Not hardware FP16 arithmetic.
inline float fp16_round(float x) {
#if defined(__F16C__)
    return _cvtsh_ss(_cvtss_sh(x, _MM_FROUND_TO_NEAREST_INT | _MM_FROUND_NO_EXC));
#else
    uint32_t u;
    std::memcpy(&u, &x, 4);
    uint32_t sign = u & 0x80000000u;
    uint32_t exp = (u >> 23) & 0xff, mant = u & 0x7fffffu;
    if (exp == 0xff) return x;
    int e = int(exp) - 127;
    if (e > 15) { uint32_t r = sign | 0x7f800000u; float f; std::memcpy(&f, &r, 4); return f; }
    if (e < -24) { float f; uint32_t r = sign; std::memcpy(&f, &r, 4); return f; }
    if (e < -14) {
        uint32_t m = (mant | 0x800000u) >> (-e - 1);
        float f; uint32_t r = sign | (m << 13); std::memcpy(&f, &r, 4); return f;
    }
    (void)0;
    uint32_t lsb = (mant >> 13) & 1u;
    uint32_t round_bias = 0x0fffu + lsb;
    uint32_t r = u + round_bias;
    r &= 0xffffe000u;
    float f; std::memcpy(&f, &r, 4); return f;
#endif
}

inline float bf16_round(float x) {
    uint32_t u;
    std::memcpy(&u, &x, 4);
    if ((u & 0x7f800000u) == 0x7f800000u) return x;
    uint32_t lsb = (u >> 16) & 1u;
    u += 0x7fffu + lsb;
    u &= 0xffff0000u;
    float f; std::memcpy(&f, &u, 4); return f;
}

// Checked fixed-point rounding to nearest-even for signed int64 with scale.
inline bool fixed_from_double(double x, double scale, int64_t& out) {
    if (!std::isfinite(x)) return false;
    long double q = (long double)x * (long double)scale;
    if (q > 9.2e18L || q < -9.2e18L) return false;
    long double fl = std::floor(q);
    long double frac = q - fl;
    long double r = fl + (frac > 0.5L ? 1.0L : (frac < 0.5L ? 0.0L : (std::fmod(fl, 2.0L) != 0 ? 1.0L : 0.0L)));
    if (r > 9.2e18L || r < -9.2e18L) return false;
    out = (int64_t)r;
    return true;
}

inline int64_t mul_div_round(int64_t a, int64_t b, int64_t den) {
    // round-to-nearest signed (__int128 intermediate, checked by caller range)
    __int128 p = (__int128)a * (__int128)b;
    __int128 q = p / den;
    __int128 r = p % den;
    if (r != 0 && (2 * (r < 0 ? -r : r) >= (den < 0 ? -den : den))) q += (p < 0 ? -1 : 1);
    return (int64_t)q;
}

inline void json_str(FILE* f, const char* s) { std::fprintf(f, "\"%s\"", s); }

struct Row {
    std::string bench, rep, mode, isa, note;
    Stats st;
};

inline void print_row_json(FILE* f, const Row& r) {
    std::fprintf(f,
        "{\"bench\":\"%s\",\"rep\":\"%s\",\"mode\":\"%s\",\"isa\":\"%s\",\"note\":\"%s\","
        "\"p50_ns\":%.9g,\"p95_ns\":%.9g,\"min_ns\":%.9g,\"max_ns\":%.9g,\"mean_ns\":%.9g,"
        "\"ns_per_op\":%.9g,\"ops_per_s\":%.9g,\"cycles_per_op\":%.6g,"
        "\"samples\":%d,\"ops_per_sample\":%llu,\"checksum\":%llu}\n",
        r.bench.c_str(), r.rep.c_str(), r.mode.c_str(), r.isa.c_str(), r.note.c_str(),
        r.st.p50, r.st.p95, r.st.minv, r.st.maxv, r.st.mean,
        r.st.ns_per_op, r.st.ops_per_s, r.st.cycles_per_op,
        r.st.samples, (unsigned long long)r.st.ops_per_sample, (unsigned long long)r.st.checksum);
}

} // namespace aatrd
