// TerraLab RD-2 / B1 — overlay of two independent casts, C++20 implementation.
// MODEL_ONLY: base 44-rune table was absent; surrogate table is formula-driven.
// Units: temperature mK, velocity mm/s, weight dimensionless. Exact int64 math.
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

static constexpr int GRID = 16;
static constexpr int RUNES = 44;
static constexpr int RADIUS = 4;

static constexpr int64_t T_BASE = 300000, T_MIN = 250000, T_MAX = 350000;
static constexpr int64_t V_BASE = 10000, V_MIN = 0, V_MAX = 30000;

static constexpr int CAST_A_X = 4, CAST_A_Y = 4;
static constexpr int CAST_B_X = 8, CAST_B_Y = 8;

static constexpr int64_t SUR_T_SCALE = 250;
static constexpr int64_t SUR_V_SCALE = 40;

using Grid = std::array<std::array<int64_t, GRID>, GRID>;
using Cell = std::pair<int, int>;

static int64_t clamp_val(int64_t x, int64_t lo, int64_t hi) {
    if (x < lo) return lo;
    if (x > hi) return hi;
    return x;
}

static int weight(int x, int y, int cx, int cy) {
    int d = std::max(std::abs(x - cx), std::abs(y - cy));
    int w = RADIUS - d;
    return w > 1 ? w : 1;
}

static std::vector<Cell> footprint(int cx, int cy) {
    std::vector<Cell> out;
    for (int y = std::max(0, cy - RADIUS); y <= std::min(GRID - 1, cy + RADIUS); ++y)
        for (int x = std::max(0, cx - RADIUS); x <= std::min(GRID - 1, cx + RADIUS); ++x)
            out.emplace_back(x, y);
    return out;
}

static Grid base_grid(int64_t value) {
    Grid g{};
    for (auto &row : g) row.fill(value);
    return g;
}

static std::pair<std::vector<int64_t>, std::vector<int64_t>> rune_deltas() {
    std::vector<int64_t> dt, dv;
    dt.reserve(RUNES);
    dv.reserve(RUNES);
    for (int r = 0; r < RUNES; ++r) {
        dt.push_back((int64_t)(((r * 131 + 7) % 101) - 50) * SUR_T_SCALE);
        dv.push_back((int64_t)(((r * 71 + 3) % 89) - 44) * SUR_V_SCALE);
    }
    return {dt, dv};
}

struct ChainResult {
    Grid grid;
    int64_t clamped = 0;
};

static ChainResult apply_chain(const Grid &in, int cx, int cy,
                               const std::vector<int64_t> &deltas,
                               int64_t lo, int64_t hi, bool clamp_each_rune = true) {
    Grid g = in;
    int64_t clamped = 0;
    auto cells = footprint(cx, cy);
    for (int r = 0; r < RUNES; ++r) {
        int64_t d = deltas[r];
        for (auto &c : cells) {
            int x = c.first, y = c.second;
            int w = weight(x, y, cx, cy);
            int64_t raw = g[y][x] + d * w;
            int64_t val = clamp_each_rune ? clamp_val(raw, lo, hi) : raw;
            if (val != raw) ++clamped;
            g[y][x] = val;
        }
    }
    if (!clamp_each_rune) {
        for (int y = 0; y < GRID; ++y)
            for (int x = 0; x < GRID; ++x) {
                int64_t raw = g[y][x];
                int64_t val = clamp_val(raw, lo, hi);
                if (val != raw) ++clamped;
                g[y][x] = val;
            }
    }
    return {g, clamped};
}

static Grid solve_simultaneous(int64_t base, const std::vector<Cell> &fpA,
                               const std::vector<Cell> &fpB,
                               const std::vector<int64_t> &deltas,
                               int64_t lo, int64_t hi) {
    Grid g = base_grid(base);
    std::set<Cell> all;
    for (auto &c : fpA) all.insert(c);
    for (auto &c : fpB) all.insert(c);
    std::set<Cell> setA(fpA.begin(), fpA.end()), setB(fpB.begin(), fpB.end());
    int64_t sd = 0;
    for (int64_t d : deltas) sd += d;
    for (auto &c : all) {
        int64_t raw = base;
        if (setA.count(c)) raw += sd * weight(c.first, c.second, CAST_A_X, CAST_A_Y);
        if (setB.count(c)) raw += sd * weight(c.first, c.second, CAST_B_X, CAST_B_Y);
        g[c.second][c.first] = clamp_val(raw, lo, hi);
    }
    return g;
}

static std::string fnv1a_grid(const Grid &g) {
    uint64_t h = 0xCBF29CE484222325ULL;
    for (int y = 0; y < GRID; ++y)
        for (int x = 0; x < GRID; ++x) {
            uint64_t v = (uint64_t)g[y][x];
            for (int b = 0; b < 8; ++b) {
                h ^= (v >> (8 * b)) & 0xFFULL;
                h *= 0x100000001B3ULL;
            }
        }
    char buf[32];
    std::snprintf(buf, sizeof buf, "%016llx", (unsigned long long)h);
    return std::string(buf);
}

struct OrderCell {
    int x, y;
    int64_t ab, ba;
};

struct ChannelResult {
    std::string channel;
    int64_t base, lo, hi;
    int64_t delta_sum;
    int64_t clampedA, clampedB, clampedAB, clampedBA;
    std::string csA, csB, csAB, csBA, csSIM;
    int64_t overlap_count = 0, order_sensitive_count = 0, sim_differs_count = 0,
            sim_vs_any_seq_count = 0;
    std::vector<OrderCell> order_cells;
};

static ChannelResult run_channel(const std::string &name, int64_t base, int64_t lo, int64_t hi,
                                 const std::vector<int64_t> &deltas, bool clamp_each_rune = true) {
    auto fpA = footprint(CAST_A_X, CAST_A_Y);
    auto fpB = footprint(CAST_B_X, CAST_B_Y);
    std::set<Cell> ovset(fpA.begin(), fpA.end());
    for (auto &c : fpB) ovset.insert(c); // will filter below
    std::set<Cell> setA(fpA.begin(), fpA.end()), setB(fpB.begin(), fpB.end());
    std::vector<Cell> ov;
    for (auto &c : setA)
        if (setB.count(c)) ov.push_back(c);
    std::sort(ov.begin(), ov.end());

    Grid g0 = base_grid(base);
    auto A = apply_chain(g0, CAST_A_X, CAST_A_Y, deltas, lo, hi, clamp_each_rune);
    auto B = apply_chain(g0, CAST_B_X, CAST_B_Y, deltas, lo, hi, clamp_each_rune);
    auto AB = apply_chain(A.grid, CAST_B_X, CAST_B_Y, deltas, lo, hi, clamp_each_rune);
    auto BA = apply_chain(B.grid, CAST_A_X, CAST_A_Y, deltas, lo, hi, clamp_each_rune);
    Grid SIM = solve_simultaneous(base, fpA, fpB, deltas, lo, hi);

    ChannelResult out;
    out.channel = name;
    out.base = base; out.lo = lo; out.hi = hi;
    int64_t sd = 0;
    for (int64_t d : deltas) sd += d;
    out.delta_sum = sd;
    out.clampedA = A.clamped; out.clampedB = B.clamped;
    out.clampedAB = AB.clamped; out.clampedBA = BA.clamped;
    out.csA = fnv1a_grid(A.grid); out.csB = fnv1a_grid(B.grid);
    out.csAB = fnv1a_grid(AB.grid); out.csBA = fnv1a_grid(BA.grid);
    out.csSIM = fnv1a_grid(SIM);

    out.overlap_count = (int64_t)ov.size();
    for (auto &c : ov) {
        int64_t ab = AB.grid[c.second][c.first];
        int64_t ba = BA.grid[c.second][c.first];
        int64_t sm = SIM[c.second][c.first];
        if (ab != ba) {
            ++out.order_sensitive_count;
            out.order_cells.push_back({c.first, c.second, ab, ba});
        }
        if (sm != ab || sm != ba) ++out.sim_differs_count;
    }
    std::set<Cell> all(setA.begin(), setA.end());
    all.insert(setB.begin(), setB.end());
    for (auto &c : all) {
        int64_t sm = SIM[c.second][c.first];
        int64_t ab = AB.grid[c.second][c.first];
        int64_t ba = BA.grid[c.second][c.first];
        if (sm != ab && sm != ba) ++out.sim_vs_any_seq_count;
    }
    return out;
}

static void emit_json(const ChannelResult &t, const ChannelResult &v) {
    auto emit_ch = [](const ChannelResult &c, bool trailing) {
        std::cout << "  \"" << c.channel << "\": {\n";
        std::cout << "    \"base\": " << c.base << ", \"min\": " << c.lo << ", \"max\": " << c.hi << ",\n";
        std::cout << "    \"rune_delta_sum\": " << c.delta_sum << ",\n";
        std::cout << "    \"clamped_updates\": {\"A\": " << c.clampedA << ", \"B\": " << c.clampedB
                  << ", \"AB\": " << c.clampedAB << ", \"BA\": " << c.clampedBA << "},\n";
        std::cout << "    \"checksum\": {\"A\": \"" << c.csA << "\", \"B\": \"" << c.csB
                  << "\", \"AB\": \"" << c.csAB << "\", \"BA\": \"" << c.csBA
                  << "\", \"SIM\": \"" << c.csSIM << "\"},\n";
        std::cout << "    \"overlap_cell_count\": " << c.overlap_count << ",\n";
        std::cout << "    \"order_sensitive_count\": " << c.order_sensitive_count << ",\n";
        std::cout << "    \"sim_differs_count\": " << c.sim_differs_count << ",\n";
        std::cout << "    \"sim_vs_any_sequential_count\": " << c.sim_vs_any_seq_count << ",\n";
        std::cout << "    \"order_sensitive_cells\": [";
        for (size_t i = 0; i < c.order_cells.size(); ++i) {
            auto &o = c.order_cells[i];
            if (i) std::cout << ", ";
            std::cout << "{\"x\": " << o.x << ", \"y\": " << o.y
                      << ", \"AB\": " << o.ab << ", \"BA\": " << o.ba << "}";
        }
        std::cout << "]\n  }" << (trailing ? "," : "") << "\n";
    };
    std::cout << "{\n  \"experiment\": \"TerraLab RD-2 B1 overlay (C++20, MODEL_ONLY)\",\n";
    std::cout << "  \"mode\": \"MODEL_ONLY\",\n";
    std::cout << "  \"grid\": " << GRID << ", \"runes\": " << RUNES << ", \"radius\": " << RADIUS << ",\n";
    std::cout << "  \"cast_centers\": {\"A\": [" << CAST_A_X << ", " << CAST_A_Y
              << "], \"B\": [" << CAST_B_X << ", " << CAST_B_Y << "]},\n";
    std::cout << "  \"units\": {\"temperature\": \"mK\", \"velocity\": \"mm/s\", \"weight\": \"dimensionless\", \"state_tolerance\": 0},\n";
    emit_ch(t, true);
    emit_ch(v, false);
    std::cout << "}\n";
}

int main(int argc, char **argv) {
    bool bad_clamp = false;
    bool timing = false;
    int repeats = 200, warmup = 20;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--bad-clamp") == 0) bad_clamp = true;
        else if (std::strcmp(argv[i], "--timing") == 0) timing = true;
        else if (std::strcmp(argv[i], "--repeats") == 0 && i + 1 < argc) repeats = std::atoi(argv[++i]);
        else if (std::strcmp(argv[i], "--warmup") == 0 && i + 1 < argc) warmup = std::atoi(argv[++i]);
    }
    auto [dt, dv] = rune_deltas();
    auto t = run_channel("temperature", T_BASE, T_MIN, T_MAX, dt, !bad_clamp);
    auto v = run_channel("velocity", V_BASE, V_MIN, V_MAX, dv, !bad_clamp);
    emit_json(t, v);

    if (timing) {
        for (int i = 0; i < warmup; ++i) {
            run_channel("temperature", T_BASE, T_MIN, T_MAX, dt, true);
            run_channel("velocity", V_BASE, V_MIN, V_MAX, dv, true);
        }
        std::vector<int64_t> samples;
        for (int i = 0; i < repeats; ++i) {
            auto s0 = std::chrono::high_resolution_clock::now();
            run_channel("temperature", T_BASE, T_MIN, T_MAX, dt, true);
            run_channel("velocity", V_BASE, V_MIN, V_MAX, dv, true);
            auto s1 = std::chrono::high_resolution_clock::now();
            samples.push_back(std::chrono::duration_cast<std::chrono::nanoseconds>(s1 - s0).count());
        }
        std::sort(samples.begin(), samples.end());
        int64_t median = samples[samples.size() / 2];
        int64_t p95 = samples[(size_t)(samples.size() * 0.95) - 1];
        std::fprintf(stderr,
                     "TIMING cpp repeats=%d warmup=%d best_ns=%lld median_ns=%lld p95_ns=%lld\n",
                     repeats, warmup, (long long)samples.front(), (long long)median, (long long)p95);
    }
    return 0;
}
