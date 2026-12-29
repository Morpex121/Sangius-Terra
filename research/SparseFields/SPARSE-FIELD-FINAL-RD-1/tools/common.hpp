// SPARSE-FIELD-FINAL-RD-1: offline harness common utilities.
// Provenance: copied from ADAPTIVE-TIME-CROSS-SYSTEM-RD-1 commit 1ea59078
// (tools/common.hpp), namespace alias added for SparseRD. Offline SYNTHETIC_REFERENCE.
#pragma once
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

namespace AdaptiveTimeRD
{
using int64 = int64_t;
using uint64 = uint64_t;
using Clock = std::chrono::steady_clock;

inline double NowNs() { return std::chrono::duration<double, std::nano>(Clock::now().time_since_epoch()).count(); }

struct AllocCounters { uint64 Calls = 0, Bytes = 0; };
inline AllocCounters& Allocs() { static AllocCounters C; return C; }

struct SplitMix64
{
    uint64 State;
    explicit SplitMix64(uint64 Seed) : State(Seed) {}
    uint64 Next()
    {
        uint64 Z = (State += 0x9E3779B97F4A7C15ull);
        Z = (Z ^ (Z >> 30)) * 0xBF58476D1CE4E5B9ull;
        Z = (Z ^ (Z >> 27)) * 0x94D049BB133111EBull;
        return Z ^ (Z >> 31);
    }
    double Unit() { return static_cast<double>(Next() >> 11) * (1.0 / 9007199254740992.0); }
    double Range(double Lo, double Hi) { return Lo + (Hi - Lo) * Unit(); }
};

inline double Median(std::vector<double> V)
{
    if (V.empty()) return 0.0;
    std::sort(V.begin(), V.end());
    const size_t N = V.size();
    return (N & 1) ? V[N / 2] : 0.5 * (V[N / 2 - 1] + V[N / 2]);
}
inline double Percentile(std::vector<double> V, double P)
{
    if (V.empty()) return 0.0;
    std::sort(V.begin(), V.end());
    int Idx = static_cast<int>(std::ceil(P * V.size())) - 1;
    Idx = std::max(0, std::min(Idx, static_cast<int>(V.size()) - 1));
    return V[Idx];
}
inline double P99(std::vector<double> V) { return Percentile(std::move(V), 0.99); }

// FNV-1a over double bit patterns / ints, fixed order.
struct StateHash
{
    uint64 H = 1469598103934665603ull;
    void Mix(uint64 V) { H ^= V; H *= 1099511628211ull; }
    void MixDouble(double V) { uint64 B; std::memcpy(&B, &V, 8); Mix(B); }
    void MixInt(int64 V) { Mix(static_cast<uint64>(V)); }
    void MixVec(const std::vector<double>& V)
    {
        Mix(static_cast<uint64>(V.size()));
        for (double X : V) MixDouble(X);
    }
};

inline bool IsFinite(double X) { return std::isfinite(X); }
inline double AbsErr(double A, double B) { return std::fabs(A - B); }

template <class T>
inline double RelErr(T A, T B, double Floor = 1e-30)
{
    return std::fabs(A - B) / std::max(Floor, std::max(std::fabs(A), std::fabs(B)));
}

inline std::string JsonEscape(const std::string& S)
{
    std::string R;
    for (char C : S)
    {
        if (C == '"' || C == '\\') { R.push_back('\\'); R.push_back(C); }
        else if (C == '\n') R += "\\n";
        else R.push_back(C);
    }
    return R;
}
}

namespace SparseRD { using namespace AdaptiveTimeRD; }
