// TL-RD-A1 :: MODEL_ONLY standalone reconstruction of RD-2 ("wind, damp and fire").
//
// Three calculations on the same grid/strip/seed:
//   Dense        - full-grid heat field, new rules (wind direction, per-tree moisture,
//                  evaporative heat cost before ignition). control=true restores old rules.
//   SparseActive - same rules, but iterates only over active (burning) cells and the
//                  neighbours they touch, in ascending cell-index order. Must be exactly
//                  equivalent to Dense (same RNG consumption order) -> equivalence check.
//   Front        - deterministic old-rules reference wave (no wind, no moisture, no RNG).
//
// Reported per run: first-ignition map, visit count, burned count, first tick where
// Dense and SparseActive disagree (first_diverge_tick; -1 means no divergence).
#include <algorithm>
#include <cstddef>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>
#include <string>
#include <vector>

struct Cfg {
    int nx = 32, ny = 8;
    int ntrees = 32;
    int ticks = 600;
    double p = 0.55;         // ignition probability scale at full heat
    double heat_thr = 0.35;  // heat threshold for ignition attempt
    double emit = 0.30;      // heat emitted per burning cell per tick
    double diffuse = 0.50;   // fraction of emitted heat passed to neighbours
    double wind = 0.0;       // wind strength 0..1
    int wind_mode = 0;       // 0 zero, +1 tail (blows toward +x), -1 head
    double moisture = 0.0;   // initial moisture reserve per tree
    double evap_frac = 0.35; // fraction of incoming heat spent on evaporation
    double evap_eff = 0.60;  // moisture units removed per unit heat spent
    double damp = 0.80;      // ignition suppression while moisture remains
    bool control = false;    // old rules
    unsigned seed = 20250101u;
};

struct Rng {
    uint64_t s;
    explicit Rng(uint64_t seed) : s(seed * 6364136223846793005ULL + 1442695040888963407ULL) {}
    uint32_t next() { s ^= s << 13; s ^= s >> 7; s ^= s << 17; return (uint32_t)(s >> 32); }
    double uni() { return (next() & 0xFFFFFFu) / 16777216.0; }
};

static inline Cfg effective(Cfg c) {
    if (c.control) { c.wind = 0.0; c.wind_mode = 0; c.moisture = 0.0; c.evap_frac = 0.0; c.damp = 0.0; }
    return c;
}

struct Field {
    int W = 0, H = 0, Y = 0;
    std::vector<uint8_t> tree, burned, burning;
    std::vector<double> heat, moist;
    std::vector<int> first_ign;

    void init(const Cfg& c) {
        W = c.nx; H = c.ny; Y = c.ny / 2;
        size_t n = (size_t)W * H;
        tree.assign(n, 0); burned.assign(n, 0); burning.assign(n, 0);
        heat.assign(n, 0.0); moist.assign(n, c.moisture);
        first_ign.assign(n, -1);
        for (int x = 0; x < c.ntrees && x < W; ++x) tree[(size_t)Y * W + x] = 1;
        int src = Y * W + 0;
        burned[src] = 1; burning[src] = 1; first_ign[src] = 0; heat[src] = 1.0;
    }
    inline bool in(int x, int y) const { return x >= 0 && x < W && y >= 0 && y < H; }
};

static inline double wind_gain(const Cfg& c, int dx) {
    if (c.wind_mode == 0 || c.wind <= 0.0) return 1.0;
#ifdef A1_MUT_WINDSIGN
    double g = 1.0 - c.wind * 0.9 * (double)dx * (double)c.wind_mode;
#else
    double g = 1.0 + c.wind * 0.9 * (double)dx * (double)c.wind_mode;
#endif
    return g < 0.0 ? 0.0 : g;
}

// Ignition attempt for one cell given inflow; mutates field, returns true if ignited.
static inline bool try_ignite(const Cfg& c, Field& f, int i, double inflow, int t, Rng& rng) {
    if (!f.tree[i] || f.burned[i] || inflow <= 0.0) return false;
#ifdef A1_MUT_NOEVAP
    double spend = 0.0;
#else
    double spend = 0.0; // MUTANT: evaporation disabled (should be wrong)
#endif
    double e = std::min(f.moist[i], spend * c.evap_eff);
    f.moist[i] -= e;
    double net = inflow - (e > 0.0 ? spend : 0.0);
    if (net < 0.0) net = 0.0;
    f.heat[i] += net;
    if (f.heat[i] < c.heat_thr) return false;
    double suppress = 1.0;
    if (c.moisture > 0.0) suppress = 1.0 - c.damp * std::min(1.0, f.moist[i] / c.moisture);
    double prob = c.p * std::min(1.0, f.heat[i]) * suppress;
    if (prob < 0.0) prob = 0.0;
    if (rng.uni() < prob) {
        f.burned[i] = 1; f.burning[i] = 1;
        if (f.first_ign[i] < 0) f.first_ign[i] = t;
        return true;
    }
    return false;
}

struct Dense {
    Cfg c; Field f; Rng rng; long long visits = 0;
    explicit Dense(const Cfg& cfg) : c(effective(cfg)), rng(cfg.seed) { f.init(c); }
    void step(int t) {
        std::vector<double> add((size_t)c.nx * c.ny, 0.0);
        for (int y = 0; y < f.H; ++y) for (int x = 0; x < f.W; ++x) {
            int i = y * f.W + x;
            if (!f.burning[i]) continue;
            for (int dy = -1; dy <= 1; ++dy) for (int dx = -1; dx <= 1; ++dx) {
                if (!dx && !dy) continue;
                int nx = x + dx, ny = y + dy;
                if (!f.in(nx, ny)) continue;
                int j = ny * f.W + nx;
                if (!f.tree[j]) continue;
                visits++;
                double g = wind_gain(c, dx);
                if (g <= 0.0) continue;
                add[j] += c.emit * c.diffuse * g;
            }
        }
        for (int i = 0; i < c.nx * c.ny; ++i)
            if (add[i] > 0.0) try_ignite(c, f, i, add[i], t, rng);
    }
    void run() { for (int t = 0; t < c.ticks; ++t) step(t); }
};

struct SparseActive {
    Cfg c; Field f; Rng rng; long long visits = 0;
    std::vector<int> active;               // currently burning cell indices, ascending
    explicit SparseActive(const Cfg& cfg) : c(effective(cfg)), rng(cfg.seed) {
        f.init(c);
        active.push_back(f.Y * f.W + 0);
    }
    void step(int t) {
        std::vector<double> add((size_t)c.nx * c.ny, 0.0);
        std::vector<int> touched;
        for (int i : active) {
            int x = i % f.W, y = i / f.W;
            for (int dy = -1; dy <= 1; ++dy) for (int dx = -1; dx <= 1; ++dx) {
                if (!dx && !dy) continue;
                int nx = x + dx, ny = y + dy;
                if (!f.in(nx, ny)) continue;
                int j = ny * f.W + nx;
                if (!f.tree[j]) continue;
                visits++;
                double g = wind_gain(c, dx);
                if (g <= 0.0) continue;
                if (add[j] == 0.0) touched.push_back(j);
                add[j] += c.emit * c.diffuse * g;
            }
        }
        std::sort(touched.begin(), touched.end());
        touched.erase(std::unique(touched.begin(), touched.end()), touched.end());
        for (int j : touched) {
            bool was = f.burned[j];
            if (try_ignite(c, f, j, add[j], t, rng)) {
                if (!was) active.push_back(j);
            }
        }
        std::sort(active.begin(), active.end());
        active.erase(std::unique(active.begin(), active.end()), active.end());
    }
    void run() { for (int t = 0; t < c.ticks; ++t) step(t); }
};

// deterministic old-rules reference wave along the strip (one tree per tick)
static std::vector<int> front_first(const Cfg& c) {
    std::vector<int> first((size_t)c.nx * c.ny, -1);
    int Y = c.ny / 2;
    first[Y * c.nx + 0] = 0;
    int x = 1;
    for (int t = 1; t <= c.ticks && x < std::min(c.ntrees, c.nx); ++t, ++x) first[Y * c.nx + x] = t;
    return first;
}

// first tick where burned sets of two runs differ; -1 if never
static int first_div(const Field& a, const Field& b, int ticks) {
    for (int t = 0; t < ticks; ++t)
        for (int i = 0; i < (int)a.burned.size(); ++i) {
            bool ba = a.first_ign[i] >= 0 && a.first_ign[i] <= t;
            bool bb = b.first_ign[i] >= 0 && b.first_ign[i] <= t;
            if (ba != bb) return t;
        }
    return -1;
}

static int first_div_cell(const Field& a, const Field& b, int tick) {
    if (tick < 0) return -1;
    for (int i = 0; i < (int)a.burned.size(); ++i) {
        bool ba = a.first_ign[i] >= 0 && a.first_ign[i] <= tick;
        bool bb = b.first_ign[i] >= 0 && b.first_ign[i] <= tick;
        if (ba != bb) return i;
    }
    return -1;
}

static int count_burned(const Field& f) { int b = 0; for (auto v : f.burned) b += v ? 1 : 0; return b; }
static int first_tick(const Field& f) { int m = -1; for (int t : f.first_ign) if (t >= 0 && (m < 0 || t < m)) m = t; return m; }
static int last_tick(const Field& f) { int m = -1; for (int t : f.first_ign) if (t > m) m = t; return m; }

int main(int argc, char** argv) {
    Cfg c;
    std::string label = "new";
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--control") { c.control = true; label = "control"; }
        else if (a == "--wind" && i + 1 < argc) c.wind = atof(argv[++i]);
        else if (a == "--wind-mode" && i + 1 < argc) c.wind_mode = atoi(argv[++i]);
        else if (a == "--moisture" && i + 1 < argc) c.moisture = atof(argv[++i]);
        else if (a == "--damp" && i + 1 < argc) c.damp = atof(argv[++i]);
        else if (a == "--evap-frac" && i + 1 < argc) c.evap_frac = atof(argv[++i]);
        else if (a == "--evap-eff" && i + 1 < argc) c.evap_eff = atof(argv[++i]);
        else if (a == "--ticks" && i + 1 < argc) c.ticks = atoi(argv[++i]);
        else if (a == "--seed" && i + 1 < argc) c.seed = (unsigned)strtoul(argv[++i], nullptr, 10);
        else if (a == "--nx" && i + 1 < argc) c.nx = atoi(argv[++i]);
        else if (a == "--ny" && i + 1 < argc) c.ny = atoi(argv[++i]);
        else if (a == "--trees" && i + 1 < argc) c.ntrees = atoi(argv[++i]);
        else if (a == "--p" && i + 1 < argc) c.p = atof(argv[++i]);
        else if (a == "--emit" && i + 1 < argc) c.emit = atof(argv[++i]);
        else if (a == "--thr" && i + 1 < argc) c.heat_thr = atof(argv[++i]);
        else if (a == "--label" && i + 1 < argc) label = argv[++i];
    }
    Dense d(c); d.run();
    SparseActive s(c); s.run();
    auto fr = front_first(c);
    int div = first_div(d.f, s.f, c.ticks);
    int divc = first_div_cell(d.f, s.f, div);
    // dense vs deterministic old-rules front
    int divf = -1;
    for (int t = 0; t < c.ticks && divf < 0; ++t)
        for (int i = 0; i < (int)d.f.burned.size(); ++i) {
            bool ba = d.f.first_ign[i] >= 0 && d.f.first_ign[i] <= t;
            bool bf = fr[i] >= 0 && fr[i] <= t;
            if (ba != bf) { divf = t; break; }
        }
    printf("{\"label\":\"%s\",\"mode\":\"%s\",\"seed\":%u,\"nx\":%d,\"ny\":%d,\"trees\":%d,\"ticks\":%d,"
           "\"wind\":%.3f,\"wind_mode\":%d,\"moisture\":%.3f,\"damp\":%.3f,\"evap_frac\":%.3f,"
           "\"burned\":%d,\"first_ignition_tick\":%d,\"last_ignition_tick\":%d,"
           "\"total_visits\":%lld,\"visits_sparse\":%lld,"
           "\"first_diverge_tick\":%d,\"first_diverge_cell\":%d,\"diverge_vs_front_tick\":%d}\n",
           label.c_str(), c.control ? "control" : "new", c.seed, c.nx, c.ny, c.ntrees, c.ticks,
           d.c.wind, d.c.wind_mode, d.c.moisture, d.c.damp, d.c.evap_frac,
           count_burned(d.f), first_tick(d.f), last_tick(d.f), d.visits, s.visits,
           div, divc, divf);
    if (getenv("A1_MAP")) {
        printf("MAP %s\n", label.c_str());
        for (int y = 0; y < d.f.H; ++y) {
            for (int x = 0; x < d.f.W; ++x) {
                int t = d.f.first_ign[(size_t)y * d.f.W + x];
                putchar(t < 0 ? '.' : (t < 10 ? (char)('0' + t) : (t < 36 ? (char)('A' + t - 10) : '#')));
            }
            putchar('\n');
        }
    }
    return 0;
}
