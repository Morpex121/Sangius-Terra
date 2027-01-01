// GRAND-CONVERGENCE-HAIKU-1 . 07_WORLD . SOURCE/world_core.hpp
// MODEL_ONLY portable C++ (no UE, no GPU). Deterministic 64-bit hash, saturating
// integer arithmetic, small helpers shared by world_* headers.
#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include <algorithm>

namespace w7 {

using u64 = std::uint64_t;
using i64 = std::int64_t;

inline u64 mix64(u64 z) {
    z += 0x9e3779b97f4a7c15ull;
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
    return z ^ (z >> 31);
}

// FNV-1a 64 followed by mix64 finalizer. Reimplemented independently in
// TESTS/world_oracle.py; the algorithm is intentionally simple and stable.
inline u64 hash64_bytes(const void* data, std::size_t n, u64 seed = 0xcbf29ce484222325ull) {
    const unsigned char* p = static_cast<const unsigned char*>(data);
    u64 h = 0xcbf29ce484222325ull ^ mix64(seed);
    for (std::size_t i = 0; i < n; ++i) {
        h ^= static_cast<u64>(p[i]);
        h *= 0x100000001b3ull;
    }
    return mix64(h);
}
inline u64 hash64(const std::string& s, u64 seed = 0) { return hash64_bytes(s.data(), s.size(), seed); }

inline std::string hex64(u64 v) {
    static const char* d = "0123456789abcdef";
    std::string o(16, '0');
    for (int i = 15; i >= 0; --i) { o[static_cast<std::size_t>(i)] = d[v & 0xf]; v >>= 4; }
    return o;
}

inline std::string u64s(u64 v) { return std::to_string(v); }
inline std::string i64s(i64 v) { return std::to_string(v); }

// Saturating add/mul/div guards: no signed overflow UB, deterministic clamp.
inline i64 sat_add(i64 a, i64 b) {
    if (b > 0 && a > INT64_MAX - b) return INT64_MAX;
    if (b < 0 && a < INT64_MIN - b) return INT64_MIN;
    return a + b;
}
inline i64 sat_mul(i64 a, i64 b) {
    if (a == 0 || b == 0) return 0;
    __int128 p = static_cast<__int128>(a) * static_cast<__int128>(b);
    if (p > INT64_MAX) return INT64_MAX;
    if (p < INT64_MIN) return INT64_MIN;
    return static_cast<i64>(p);
}
// floor(a / b) for b > 0, C++ integer division truncates toward zero.
inline i64 floor_div(i64 a, i64 b) {
    i64 q = a / b;
    i64 r = a % b;
    if (r != 0 && ((r < 0) != (b < 0))) --q;
    return q;
}
inline int floor_div_int(int a, int b) {
    int q = a / b;
    int r = a % b;
    if (r != 0 && ((r < 0) != (b < 0))) --q;
    return q;
}

inline std::string jesc(const std::string& s) {
    std::string o;
    for (char c : s) {
        if (c == '"' || c == '\\') { o.push_back('\\'); o.push_back(c); }
        else if (c == '\n') o += "\\n";
        else if (static_cast<unsigned char>(c) < 0x20) { o += "\\u00"; }
        else o.push_back(c);
    }
    return o;
}

} // namespace w7
