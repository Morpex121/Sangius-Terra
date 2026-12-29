// AM-VECTORIZED-PHYSICS-KERNELS-RD-2 common benchmark helpers (header-only).
// CPU timings via steady_clock + rdtsc; runtime-varying inputs; p50/p95/p99; seeded shuffle.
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

namespace avp {

static volatile uint64_t g_sink = 0;

inline uint64_t rdtsc_now() {
#if defined(_MSC_VER) || defined(_M_X64) || defined(__x86_64__)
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
inline uint64_t hash_bits(const void* p, size_t n) {
    const unsigned char* b = (const unsigned char*)p;
    uint64_t h = 1469598103934665603ULL;
    for (size_t i = 0; i < n; ++i) { h ^= b[i]; h *= 1099511628211ULL; }
    return h;
}
inline double percentile(std::vector<double> v, double p) {
    if (v.empty()) return 0.0;
    std::sort(v.begin(), v.end());
    double idx = p * double(v.size() - 1);
    size_t lo = size_t(std::floor(idx)), hi = size_t(std::ceil(idx));
    double t = idx - double(lo);
    return v[lo] * (1.0 - t) + v[hi] * t;
}
struct Stats {
    double p50 = 0, p95 = 0, p99 = 0, minv = 0, maxv = 0, mean = 0;
    double ns_per_op = 0, ops_per_s = 0, cycles_per_op = 0;
    int samples = 0;
    uint64_t ops_per_sample = 0;
    uint64_t checksum = 0;
    double first_half_median = 0, second_half_median = 0;
};

// fn(iters) performs iters logical work units and returns a checksum.
template <class F>
Stats measure_impl(F&& fn, uint64_t iters_per_sample, int samples = 30, int warmup = 5) {
    Stats s;
    s.samples = samples;
    s.ops_per_sample = iters_per_sample;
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
        s.cycles_per_op += double(tsc1 - tsc0) / double(iters_per_sample);
    }
    g_sink ^= chk;
    s.p50 = percentile(ns, 0.50);
    s.p95 = percentile(ns, 0.95);
    s.p99 = percentile(ns, 0.99);
    s.minv = percentile(ns, 0.0);
    s.maxv = percentile(ns, 1.0);
    double sum = 0; for (double x : ns) sum += x;
    s.mean = sum / double(ns.size());
    std::vector<double> h1(ns.begin(), ns.begin() + ns.size() / 2), h2(ns.begin() + ns.size() / 2, ns.end());
    s.first_half_median = percentile(h1, 0.5);
    s.second_half_median = percentile(h2, 0.5);
    s.ns_per_op = s.p50 / double(iters_per_sample);
    s.ops_per_s = s.ns_per_op > 0 ? 1e9 / s.ns_per_op : 0.0;
    s.cycles_per_op /= double(samples);
    return s;
}

// Seeded Fisher-Yates order (reproducible randomized run order).
inline void seeded_shuffle(std::vector<int>& v, uint64_t seed) {
    uint64_t st = seed;
    for (size_t i = v.size(); i > 1; --i) {
        st = splitmix64(st);
        size_t j = size_t(st % i);
        std::swap(v[i - 1], v[j]);
    }
}

// IEEE binary16 emulated rounding via F16C conversion when available; not hardware FP16 arithmetic claim.
inline float fp16_round(float x) {
#if defined(__F16C__)
    return _cvtsh_ss(_cvtss_sh(x, _MM_FROUND_TO_NEAREST_INT | _MM_FROUND_NO_EXC));
#else
    uint32_t u; std::memcpy(&u, &x, 4);
    uint32_t sign = u & 0x80000000u, exp = (u >> 23) & 0xff, mant = u & 0x7fffffu;
    if (exp == 0xff) return x;
    int e = int(exp) - 127;
    if (e > 15) { uint32_t r = sign | 0x7f800000u; float f; std::memcpy(&f, &r, 4); return f; }
    if (e < -24) { float f; uint32_t r = sign; std::memcpy(&f, &r, 4); return f; }
    if (e < -14) { uint32_t m = (mant | 0x800000u) >> (-e - 1); float f; uint32_t r = sign | (m << 13); std::memcpy(&f, &r, 4); return f; }
    uint32_t lsb = (mant >> 13) & 1u, r = (u + 0x0fffu + lsb) & 0xffffe000u;
    float f; std::memcpy(&f, &r, 4); return f;
#endif
}
inline float bf16_round(float x) {
    uint32_t u; std::memcpy(&u, &x, 4);
    if ((u & 0x7f800000u) == 0x7f800000u) return x;
    uint32_t lsb = (u >> 16) & 1u; u = (u + 0x7fffu + lsb) & 0xffff0000u;
    float f; std::memcpy(&f, &u, 4); return f;
}
inline bool fixed_from_double(double x, double scale, int64_t& out) {
    if (!std::isfinite(x)) return false;
    long double q = (long double)x * (long double)scale;
    if (!(q > -9.1e18L && q < 9.1e18L)) return false;
    long double fl = q >= 0 ? std::floor(q + 0.5L) : std::ceil(q - 0.5L);
    if (fl > 9.1e18L || fl < -9.1e18L) return false;
    out = (int64_t)fl;
    return true;
}
inline void json_num(FILE* f, double x) {
    if (!std::isfinite(x)) std::fprintf(f, "null"); else std::fprintf(f, "%.17g", x);
}
inline void print_row_json(FILE* f, const std::string& bench, const std::string& rep, const std::string& mode,
                           const std::string& isa, const std::string& note, const Stats& st, int run_order = -1) {
    std::fprintf(f,
        "{\"run_order\":%d,\"bench\":\"%s\",\"rep\":\"%s\",\"mode\":\"%s\",\"isa\":\"%s\",\"note\":\"%s\","
        "\"p50_ns\":%.9g,\"p95_ns\":%.9g,\"p99_ns\":%.9g,\"min_ns\":%.9g,\"max_ns\":%.9g,\"mean_ns\":%.9g,"
        "\"ns_per_op\":%.9g,\"ops_per_s\":%.9g,\"cycles_per_op\":%.6g,"
        "\"first_half_median_ns\":%.9g,\"second_half_median_ns\":%.9g,"
        "\"samples\":%d,\"warmup\":5,\"ops_per_sample\":%llu,\"checksum\":%llu}\n",
        run_order, bench.c_str(), rep.c_str(), mode.c_str(), isa.c_str(), note.c_str(),
        st.p50, st.p95, st.p99, st.minv, st.maxv, st.mean,
        st.ns_per_op, st.ops_per_s, st.cycles_per_op,
        st.first_half_median, st.second_half_median,
        st.samples, (unsigned long long)st.ops_per_sample, (unsigned long long)st.checksum);
}

} // namespace avp
