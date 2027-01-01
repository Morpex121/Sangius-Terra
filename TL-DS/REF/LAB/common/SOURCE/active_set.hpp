// GRAND-CONVERGENCE-HAIKU-1 · SOURCE/active_set.hpp · stage 05_PERFORMANCE
//
// Portable CPU model of an ACTIVE SET / spatial index used only to compare
// maintenance strategies.  It is a model, not a production subsystem:
//   * ARS owns visual residency (ArsSpatialPolicy, base-repro);
//   * SAR observes only (ArsContracts::FSarSample);
//   * SIM-LOAD budgets simulation (USimLoadGovernorSubsystem).
// This file introduces NO global owner and touches no production file.
//
// Strategies (same query semantics, same update stream):
//   DirectScan    - dense active id list, query scans every active item
//   Persistent    - uniform grid, every upsert/remove moves the item via
//                   swap-remove (O(1) per move), query visits 27 cells
//   Batch         - updates only mark dirty; the grid is rebuilt once per
//                   query when anything is dirty
//   Adaptive      - persistent index with HYSTERESIS: switch to batch when
//                   changed/active > hi, switch back when dirty fraction < lo
//                   for calm_needed queries and at least min_batch queries
//
// Correctness rules checked by TESTS/perf_active_tests.cpp:
//   * stale upsert (gen < current gen) is refused, position/gen unchanged;
//   * swap-remove keeps one slot per active id, no duplicates, no ghosts;
//   * all strategies return the SAME sorted id set as a brute-force scan;
//   * adaptive mode switches obey the hysteresis bounds (no per-frame thrash).
//
// Evidence level: standalone CPU (PASS_STANDALONE), no UE/GPU.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace aset {

using u64 = uint64_t;

struct Vec3 {
    double x = 0.0, y = 0.0, z = 0.0;
};

inline double dist2(const Vec3& a, const Vec3& b) {
    const double dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
    return dx * dx + dy * dy + dz * dz;
}

enum class Dist { Uniform = 0, Cluster = 1, Corridor = 2 };
inline const char* dist_name(Dist d) {
    switch (d) {
        case Dist::Uniform: return "uniform";
        case Dist::Cluster: return "cluster";
        case Dist::Corridor: return "corridor";
    }
    return "?";
}

enum class Mode { DirectScan = 0, Persistent = 1, Batch = 2, Adaptive = 3 };
inline const char* mode_name(Mode m) {
    switch (m) {
        case Mode::DirectScan: return "direct_scan";
        case Mode::Persistent: return "persistent_index";
        case Mode::Batch: return "batch_rebuild";
        case Mode::Adaptive: return "adaptive_hysteresis";
    }
    return "?";
}

// Fixed LCG (same generator as stage 04 S3/bench: seed 12345).
struct Rng {
    u64 s;
    explicit Rng(u64 seed) : s(seed) {}
    u64 next() {
        s = s * 6364136223846793005ULL + 1442695040888963407ULL;
        return s >> 33;
    }
    // next() returns 31 bits (s >> 33); scale by 2^31, not 2^53.
    double u() { return (double)next() * (1.0 / 2147483648.0); }
    int pick(int n) { return (int)(next() % (u64)n); }
};

inline double clampd(double v, double lo, double hi) { return v < lo ? lo : (v > hi ? hi : v); }

inline Vec3 pattern_pos(Dist d, Rng& r, double domain) {
    if (d == Dist::Uniform) return Vec3{r.u() * domain, r.u() * domain, r.u() * domain};
    if (d == Dist::Cluster) {
        const double c = domain * 0.5;
        // sum of three uniforms - 1.5 -> triangular-ish cluster, radius ~ 9
        return Vec3{clampd(c + (r.u() + r.u() + r.u() - 1.5) * 6.0, 0.0, domain),
                    clampd(c + (r.u() + r.u() + r.u() - 1.5) * 6.0, 0.0, domain),
                    clampd(c + (r.u() + r.u() + r.u() - 1.5) * 6.0, 0.0, domain)};
    }
    // Corridor: a thin tube along X at the middle of the domain.
    const double mid = domain * 0.5;
    return Vec3{r.u() * domain, clampd(mid + (r.u() - 0.5) * 3.0, 0.0, domain),
                clampd(mid + (r.u() - 0.5) * 3.0, 0.0, domain)};
}

inline Vec3 query_center(Dist d, Rng& r, double domain) {
    if (d == Dist::Uniform) return Vec3{r.u() * domain, r.u() * domain, r.u() * domain};
    const double c = domain * 0.5;
    if (d == Dist::Cluster) return Vec3{clampd(c + (r.u() - 0.5) * 16.0, 0.0, domain),
                                        clampd(c + (r.u() - 0.5) * 16.0, 0.0, domain),
                                        clampd(c + (r.u() - 0.5) * 16.0, 0.0, domain)};
    return Vec3{r.u() * domain, c, c};
}

struct WorldSpec {
    int n = 0;
    Dist dist = Dist::Uniform;
    int active_count = 0;
    double domain = 100.0;
    double radius = 10.0;
    double cell = 10.0;
};

struct Stats {
    long long upserts = 0, stale = 0, refused = 0;
    long long removes = 0, removes_absent = 0;
    long long queries = 0, results = 0;
    long long moves = 0, swaps = 0, rebuilds = 0;
    long long mode_switches = 0, batch_queries = 0, persistent_queries = 0;
    long long changed_since_query = 0;
    long long max_query_results = 0;
};

class ActiveSet {
public:
    ActiveSet(const WorldSpec& in_spec, Mode in_mode)
        : spec(in_spec), mode(in_mode), pos(in_spec.n), gen(in_spec.n, 1u), active(in_spec.n, 0),
          active_slot(in_spec.n, -1), cell_of(in_spec.n, -1), slot_in_cell(in_spec.n, -1),
          in_grid(in_spec.n, 0), dirty_flag(in_spec.n, 0) {
        dims = std::max(1, (int)std::ceil(spec.domain / spec.cell));
        cells.resize((size_t)dims * dims * dims);
        active_ids.reserve(spec.n);
        dirty.reserve(spec.n / 4 + 16);
    }

    const WorldSpec& get_spec() const { return spec; }
    Mode get_mode() const { return mode; }
    bool adaptive_batch() const { return adaptive_batch_; }
    const Stats& get_stats() const { return stats; }

    // ---- lifecycle -------------------------------------------------------
    // Initial population: items are placed according to the distribution and
    // the first active_count ids are activated.  gen starts at 1.
    void seed(u64 seed) {
        Rng r(seed);
        for (int i = 0; i < spec.n; ++i) pos[i] = pattern_pos(spec.dist, r, spec.domain);
        const int act = std::min(spec.n, std::max(0, spec.active_count));
        for (int i = 0; i < act; ++i) upsert(i, pos[i], 1u);
        stats.changed_since_query = 0;
    }

    // Upsert: gen < current gen is a STALE write -> refused, nothing changes.
    // gen >= current gen replaces position/generation and activates the item.
    bool upsert(int id, const Vec3& p, uint32_t g) {
        ++stats.upserts;
        if (id < 0 || id >= spec.n) { ++stats.refused; return false; }
        if (!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z)) { ++stats.refused; return false; }
        if (g < gen[id]) { ++stats.stale; return false; }
        const bool was = active[id] != 0;
        pos[id] = p;
        gen[id] = g;
        active[id] = 1;
        if (!was) {
            active_slot[id] = (int)active_ids.size();
            active_ids.push_back(id);
        }
        if (effective_persistent()) {
            if (in_grid[id]) {
                const int nc = cell_index(p);
                if (nc != cell_of[id]) {
                    grid_remove(id);
                    grid_add(id);
                    ++stats.moves;
                }
            } else {
                grid_add(id);
            }
        } else if (effective_batch()) {
            mark_dirty(id);
        }
        ++stats.changed_since_query;
        ++frame_updates_;
        return true;
    }

    bool remove(int id) {
        if (id < 0 || id >= spec.n) { ++stats.refused; return false; }
        if (!active[id]) { ++stats.removes_absent; return false; }
        active[id] = 0;
        // swap-remove from the dense active list
        const int s = active_slot[id];
        const int last = active_ids.back();
        active_ids[s] = last;
        active_slot[last] = s;
        active_ids.pop_back();
        active_slot[id] = -1;
        if (in_grid[id]) grid_remove(id);
        if (effective_batch()) mark_dirty(id);
        ++stats.changed_since_query;
        ++frame_updates_;
        ++stats.removes;
        return true;
    }

    // Query: ids inside radius, sorted ascending, identical for every mode.
    void query(const Vec3& c, double r, std::vector<int>& out) {
        ++stats.queries;
        out.clear();
        const double r2 = r * r;
        if (mode == Mode::DirectScan) {
            for (int id : active_ids) if (dist2(pos[id], c) <= r2) out.push_back(id);
            std::sort(out.begin(), out.end());
        } else {
            const double frac = active_ids.empty() ? 0.0
                                                   : (double)frame_updates_ / (double)active_ids.size();
            if (mode == Mode::Adaptive && !frame_has_query_) {
                frame_has_query_ = true;
                if (!adaptive_batch_) {
                    if (frac > hi_) {
                        adaptive_batch_ = true;
                        batch_frames_ = 0;
                        calm_frames_ = 0;
                        dirty.clear();
                        for (int id : active_ids) dirty_flag[id] = 0;
                        ++stats.mode_switches;
                    }
                } else {
                    ++batch_frames_;
                    if (frac < lo_) ++calm_frames_;
                    else calm_frames_ = 0;
                    if (calm_frames_ >= calm_needed_ && batch_frames_ >= min_batch_frames_) {
                        adaptive_batch_ = false;
                        calm_frames_ = 0;
                        ++stats.mode_switches;
                    }
                }
            }
            if (effective_batch()) {
                ++stats.batch_queries;
                if (!dirty.empty()) rebuild_grid();
            } else {
                ++stats.persistent_queries;
            }
            // gather the neighbourhood (27 cells when r <= cell)
            const int range = std::max(1, (int)std::ceil(r / spec.cell));
            const int cx = cell_coord(c.x), cy = cell_coord(c.y), cz = cell_coord(c.z);
            for (int dz = -range; dz <= range; ++dz) {
                const int z = cz + dz;
                if (z < 0 || z >= dims) continue;
                for (int dy = -range; dy <= range; ++dy) {
                    const int y = cy + dy;
                    if (y < 0 || y >= dims) continue;
                    for (int dx = -range; dx <= range; ++dx) {
                        const int x = cx + dx;
                        if (x < 0 || x >= dims) continue;
                        const auto& bucket = cells[cell_flat(x, y, z)];
                        for (int id : bucket) if (dist2(pos[id], c) <= r2) out.push_back(id);
                    }
                }
            }
            std::sort(out.begin(), out.end());
        }
        stats.results += (long long)out.size();
        if ((long long)out.size() > stats.max_query_results) stats.max_query_results = (long long)out.size();
        stats.changed_since_query = 0;
    }

    // Frame boundary for the adaptive policy: churn is evaluated once per
    // frame (first query after updates), never re-evaluated per query inside
    // the same frame.  Call at the start of every frame BEFORE updates.
    void begin_frame() { frame_updates_ = 0; frame_has_query_ = false; }

    const Vec3& position(int id) const { return pos[id]; }
    bool is_active(int id) const { return id >= 0 && id < spec.n && active[id] != 0; }
    uint32_t generation(int id) const { return gen[id]; }
    const std::vector<int>& active_list() const { return active_ids; }
    int grid_dims() const { return dims; }

    // Thread-safe read-only query: does NOT mutate stats or rebuild anything.
    // The caller must ensure the grid is current (persistent always is; batch
    // and adaptive-batch after a normal query/rebuild).  Used for the
    // multi-thread query scaling measurement only.
    void query_ro(const Vec3& c, double r, std::vector<int>& out) const {
        out.clear();
        const double r2 = r * r;
        if (mode == Mode::DirectScan) {
            for (int id : active_ids) if (dist2(pos[id], c) <= r2) out.push_back(id);
        } else {
            const int range = std::max(1, (int)std::ceil(r / spec.cell));
            const int cx = cell_coord(c.x), cy = cell_coord(c.y), cz = cell_coord(c.z);
            for (int dz = -range; dz <= range; ++dz) {
                const int z = cz + dz;
                if (z < 0 || z >= dims) continue;
                for (int dy = -range; dy <= range; ++dy) {
                    const int y = cy + dy;
                    if (y < 0 || y >= dims) continue;
                    for (int dx = -range; dx <= range; ++dx) {
                        const int x = cx + dx;
                        if (x < 0 || x >= dims) continue;
                        for (int id : cells[cell_flat(x, y, z)])
                            if (dist2(pos[id], c) <= r2) out.push_back(id);
                    }
                }
            }
        }
        std::sort(out.begin(), out.end());
    }

    // Memory held by the structure (capacity * element size + container overhead).
    size_t bytes() const {
        size_t b = 0;
        b += pos.capacity() * sizeof(Vec3);
        b += gen.capacity() * sizeof(uint32_t);
        b += active.capacity() * sizeof(uint8_t);
        b += active_slot.capacity() * sizeof(int);
        b += active_ids.capacity() * sizeof(int);
        b += cell_of.capacity() * sizeof(int);
        b += slot_in_cell.capacity() * sizeof(int);
        b += in_grid.capacity() * sizeof(uint8_t);
        b += dirty_flag.capacity() * sizeof(uint8_t);
        b += dirty.capacity() * sizeof(int);
        b += cells.capacity() * sizeof(std::vector<int>);
        for (const auto& v : cells) b += v.capacity() * sizeof(int);
        return b;
    }

    // For tests: invariant checks.
    bool check_invariants(std::string& why) const {
        std::vector<int> seen(spec.n, 0);
        for (int id : active_ids) {
            if (id < 0 || id >= spec.n) { why = "id out of range"; return false; }
            if (!active[id]) { why = "inactive id in active_ids"; return false; }
            if (active_slot[id] < 0 || active_slot[id] >= (int)active_ids.size()) { why = "bad active_slot"; return false; }
            if (active_ids[active_slot[id]] != id) { why = "active_slot mismatch"; return false; }
            if (seen[id]++) { why = "duplicate id in active_ids"; return false; }
        }
        for (int id = 0; id < spec.n; ++id) {
            if (active[id] && active_slot[id] < 0) { why = "active id missing from active_ids"; return false; }
            if (active[id] != (seen[id] ? 1 : 0)) { why = "active mask mismatch"; return false; }
            if (in_grid[id]) {
                const int c = cell_of[id];
                if (c < 0 || c >= (int)cells.size()) { why = "bad cell_of"; return false; }
                const int s = slot_in_cell[id];
                if (s < 0 || s >= (int)cells[c].size() || cells[c][s] != id) { why = "bad slot_in_cell"; return false; }
            }
        }
        // every grid entry is active and appears once
        std::vector<int> gridseen(spec.n, 0);
        for (const auto& bucket : cells)
            for (int id : bucket) {
                if (id < 0 || id >= spec.n || !active[id]) { why = "grid holds inactive id"; return false; }
                if (gridseen[id]++) { why = "grid duplicate id"; return false; }
            }
        for (int id = 0; id < spec.n; ++id)
            if (in_grid[id] != (gridseen[id] ? 1 : 0)) { why = "in_grid mismatch"; return false; }
        return true;
    }

    // Hysteresis knobs (public for the experiment; defaults below).
    double hi_ = 0.25;
    double lo_ = 0.05;
    int calm_needed_ = 4;
    int min_batch_frames_ = 2;

private:
    bool effective_persistent() const {
        return mode == Mode::Persistent || (mode == Mode::Adaptive && !adaptive_batch_);
    }
    bool effective_batch() const { return mode == Mode::Batch || (mode == Mode::Adaptive && adaptive_batch_); }

    int cell_coord(double v) const {
        int c = (int)std::floor(v / spec.cell);
        if (c < 0) c = 0;
        if (c >= dims) c = dims - 1;
        return c;
    }
    int cell_flat(int x, int y, int z) const { return (z * dims + y) * dims + x; }
    int cell_index(const Vec3& p) const { return cell_flat(cell_coord(p.x), cell_coord(p.y), cell_coord(p.z)); }

    void grid_add(int id) {
        const int c = cell_index(pos[id]);
        cells[c].push_back(id);
        slot_in_cell[id] = (int)cells[c].size() - 1;
        cell_of[id] = c;
        in_grid[id] = 1;
    }
    void grid_remove(int id) {
        const int c = cell_of[id];
        auto& v = cells[c];
        const int s = slot_in_cell[id];
        const int last = v.back();
        v[s] = last;
        slot_in_cell[last] = s;
        v.pop_back();
        ++stats.swaps;
        cell_of[id] = -1;
        slot_in_cell[id] = -1;
        in_grid[id] = 0;
    }
    void mark_dirty(int id) {
        if (!dirty_flag[id]) {
            dirty_flag[id] = 1;
            dirty.push_back(id);
        }
    }
    void rebuild_grid() {
        for (auto& v : cells) v.clear();
        for (int id : active_ids) {
            cell_of[id] = -1;
            slot_in_cell[id] = -1;
            in_grid[id] = 0;
        }
        for (int id : active_ids) grid_add(id);
        for (int id : dirty) dirty_flag[id] = 0;
        dirty.clear();
        ++stats.rebuilds;
    }

    WorldSpec spec;
    Mode mode;
    int dims = 1;
    std::vector<Vec3> pos;
    std::vector<uint32_t> gen;
    std::vector<uint8_t> active;
    std::vector<int> active_slot;
    std::vector<int> active_ids;
    std::vector<std::vector<int>> cells;
    std::vector<int> cell_of, slot_in_cell;
    std::vector<uint8_t> in_grid;
    std::vector<uint8_t> dirty_flag;
    std::vector<int> dirty;
    bool adaptive_batch_ = false;
    bool frame_has_query_ = false;
    int batch_frames_ = 0, calm_frames_ = 0;
    long long frame_updates_ = 0;
    Stats stats;
};

// One frame of workload: deterministic updates for `count = churn * active`
// (same stream replayed identically by every strategy) followed by nq queries.
struct FrameWork {
    std::vector<int> ids;
    std::vector<Vec3> newpos;
    std::vector<Vec3> centers;
};

inline FrameWork make_frame(const WorldSpec& spec, Dist dist, double churn, u64 seed, int frame, int nq) {
    FrameWork f;
    Rng r(seed ^ (u64)(frame + 1) * 0x9E3779B97F4A7C15ULL);
    const int act = std::min(spec.n, std::max(0, spec.active_count));
    int count = (int)std::llround((double)act * churn);
    if (churn > 0.0 && act > 0 && count == 0) count = 1;
    if (count > act) count = act;
    f.ids.reserve(count);
    f.newpos.reserve(count);
    for (int k = 0; k < count; ++k) {
        const int id = act > 0 ? r.pick(act) : 0;
        f.ids.push_back(id);
        f.newpos.push_back(pattern_pos(dist, r, spec.domain));
    }
    f.centers.reserve(nq);
    for (int k = 0; k < nq; ++k) f.centers.push_back(query_center(dist, r, spec.domain));
    return f;
}

}  // namespace aset
