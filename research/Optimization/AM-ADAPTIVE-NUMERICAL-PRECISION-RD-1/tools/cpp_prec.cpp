// AM-ADAPTIVE-NUMERICAL-PRECISION-RD-1 native C++17 CPU precision benchmark/types.
// CPU only; GPU NOT_RUN. Emulated half/fixed are software conversions, not hardware acceleration.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iomanip>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

struct StateFP64 {
    double temperature_K, enthalpy_J, mass_kg, volume_m3;
    double pos_m[3], vel_m_s[3], momentum[3], com[3], damage, plastic;
    double residual; uint64_t revision, owner_epoch;
};
struct StateFP32 {
    float temperature_K, enthalpy_J, mass_kg, volume_m3;
    float pos_m[3], vel_m_s[3], momentum[3], com[3], damage, plastic;
    float residual; uint32_t revision, owner_epoch;
};
struct StateFP16Emulated { // software-emulated storage: 2 bytes per scalar
    uint16_t temperature_K, enthalpy_kJ, mass_g, pos_x, pos_y, pos_z, vel_x, vel_y, vel_z;
    uint8_t level, flags;
};
struct StateMixedFP32FP64RES {
    float enthalpy_J; double residual; double err_bound;
    uint8_t level; uint32_t revision; uint64_t owner; uint64_t operation_id;
};
struct AdaptiveScalarC {
    double stored; double residual; double err_bound;
    uint8_t level; uint32_t revision; uint64_t epoch; uint64_t owner; uint32_t hold;
};

static double now_ms() {
    using clock = std::chrono::steady_clock;
    return std::chrono::duration<double, std::milli>(clock::now().time_since_epoch()).count();
}

static double bench_accum(int kind, int n) {
    if (kind == 0) { // FP64 plain
        double v = 293.0;
        for (int i = 0; i < n; ++i) v += (i % 2 == 0 ? 0.037 : -0.037);
        return v;
    } else if (kind == 1) { // FP32 plain (hardware float)
        volatile float v = 293.0f;
        for (int i = 0; i < n; ++i) { float d = (i % 2 == 0 ? 0.037f : -0.037f); v = v + d; }
        return (double)v;
    } else if (kind == 2) { // FP32 stored + FP64 residual
        float stored = 293.0f; double res = 0.0;
        for (int i = 0; i < n; ++i) {
            double d = (i % 2 == 0 ? 0.037 : -0.037);
            double s = (double)stored + res + d;
            float ns = (float)s;
            res = s - (double)ns; stored = ns;
        }
        return (double)stored + res;
    } else if (kind == 3) { // fixed int64 scale 1e-6 K with residual
        int64_t q = (int64_t)llround(293.0 * 1e6); double res = 0.0;
        for (int i = 0; i < n; ++i) {
            double d = (i % 2 == 0 ? 0.037 : -0.037);
            double total = (double)q / 1e6 + res + d;
            int64_t nq = (int64_t)llround(total * 1e6);
            res = total - (double)nq / 1e6; q = nq;
        }
        return (double)q / 1e6 + res;
    } else { // adaptive FP32->MIXED threshold (single add path)
        AdaptiveScalarC s{293.0, 0.0, 0.0, 0, 0, 1, 0x1, 5};
        const double budget = 1e-3, hi = 0.8 * budget;
        for (int i = 0; i < n; ++i) {
            double d = (i % 2 == 0 ? 0.037 : -0.037);
            if (s.level == 0) {
                double exact = (double)(float)s.stored + d;
                float ns = (float)exact; double step_err = std::fabs((double)ns - exact);
                if (s.err_bound + step_err > hi) {
                    float st = (float)exact; s.stored = st; s.residual = exact - (double)st; s.level = 1;
                } else { s.err_bound += step_err; s.stored = ns; }
            } else if (s.level == 1) {
                double v = (double)(float)s.stored + s.residual + d;
                float ns = (float)v; s.residual = v - (double)ns; s.stored = ns;
            } else {
                s.stored += d;
            }
            s.revision++;
        }
        return (double)(float)s.stored + s.residual;
    }
}

int main(int argc, char** argv) {
    std::string mode = argc > 1 ? argv[1] : "--json";
    if (mode == "--json") {
        std::cout << std::setprecision(17);
        std::cout << "{\"sizeof\":{";
        std::cout << "\"StateFP64\":" << sizeof(StateFP64)
                  << ",\"StateFP32\":" << sizeof(StateFP32)
                  << ",\"StateFP16Emulated\":" << sizeof(StateFP16Emulated)
                  << ",\"StateMixedFP32FP64RES\":" << sizeof(StateMixedFP32FP64RES)
                  << ",\"AdaptiveScalarC\":" << sizeof(AdaptiveScalarC)
                  << ",\"double\":" << sizeof(double) << ",\"float\":" << sizeof(float)
                  << ",\"int64\":" << sizeof(int64_t) << ",\"float16_emulated_storage_bytes\":2"
                  << "},\"bench\":[";
        int ns[] = {1000, 10000, 100000, 1000000};
        bool first = true;
        for (int n : ns) {
            for (int kind = 0; kind < 5; ++kind) {
                std::vector<double> times;
                double v = 0;
                for (int r = 0; r < 8; ++r) {
                    double t0 = now_ms(); v = bench_accum(kind, n); double t1 = now_ms();
                    if (r > 0) times.push_back(t1 - t0);
                }
                std::sort(times.begin(), times.end());
                if (!first) std::cout << ","; first = false;
                const char* names[] = {"FP64_plain", "FP32_plain", "FP32_FP64RES", "FIXED_INT64_1e-6_RES", "ADAPTIVE"};
                std::cout << "{\"kind\":\"" << names[kind] << "\",\"n\":" << n
                          << ",\"p50_ms\":" << times[times.size() / 2]
                          << ",\"p95_ms\":" << times[std::min(times.size() - 1, (size_t)(0.95 * (times.size() - 1) + 0.5))]
                          << ",\"final\":" << v << "}";
            }
        }
        std::cout << "],\"conversion_bench\":[";
        // conversion cost FP64 <-> Mixed: N conversions
        int cns[] = {1000, 100000, 1000000};
        first = true;
        for (int n : cns) {
            double acc = 0.0; std::vector<double> times;
            for (int r = 0; r < 8; ++r) {
                double t0 = now_ms();
                double total = 0.0;
                for (int i = 0; i < n; ++i) {
                    double v = 293.123456789 + (i % 100) * 1e-6;
                    float s = (float)v; double res = v - (double)s;
                    double back = (double)s + res;
                    total += back;
                }
                double t1 = now_ms(); acc = total;
                if (r > 0) times.push_back(t1 - t0);
            }
            std::sort(times.begin(), times.end());
            if (!first) std::cout << ","; first = false;
            std::cout << "{\"n\":" << n << ",\"p50_ms\":" << times[times.size() / 2] << ",\"p95_ms\":" << times[times.size() - 1] << ",\"sink\":" << acc << "}";
        }
        std::cout << "]}\n";
        return 0;
    }
    return 2;
}
