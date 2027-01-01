// GRAND-CONVERGENCE-HAIKU-1 · TESTS/perf_active_tests.cpp · stage 05_PERFORMANCE
//
// P01-P20: active-set strategy equivalence, stale upsert, swap-remove,
// adaptive hysteresis, active fractions, distributions, memory accounting,
// role separation (ARS / SAR / SIM-LOAD), budget formulas and edge cases.
// Writes a JSON result and oracle inputs for TESTS/perf_oracle.py.
//
// Build: g++ -std=c++20 -O2 -ffp-contract=off -fno-fast-math -I SOURCE TESTS/perf_active_tests.cpp -o perf_active_tests
// Run:   ./perf_active_tests out.json oracle-inputs.json
#include "active_set.hpp"
#include "perf_baseline.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <limits>
#include <string>
#include <vector>

using namespace aset;

static void move_file(const std::string& from, const std::string& to) {
    std::ifstream in(from, std::ios::binary);
    std::ofstream out(to, std::ios::binary);
    out << in.rdbuf();
    in.close();
    out.close();
    std::remove(from.c_str());
}
static int g_pass = 0, g_fail = 0;
struct Row { std::string id, name, verdict, detail; };
static std::vector<Row> g_rows;
static void rec(const std::string& id, const std::string& name, bool ok, const std::string& detail) {
    (ok ? g_pass : g_fail)++;
    g_rows.push_back({id, name, ok ? "PASS" : "FAIL", detail});
    std::printf("[%s] %s %s — %s\n", ok ? "PASS" : "FAIL", id.c_str(), name.c_str(), detail.c_str());
}
static std::string esc(const std::string& s) {
    std::string r;
    for (char c : s) {
        if (c == '"' || c == '\\') { r += '\\'; r += c; }
        else if (c == '\n') r += "\\n";
        else r += c;
    }
    return r;
}
static std::string dv(double v) {
    char b[64]; std::snprintf(b, sizeof b, "%.17g", v); return std::string(b);
}
static std::string jn(double v) { return std::isfinite(v) ? dv(v) : "null"; }
static std::string jb(bool b) { return b ? "true" : "false"; }

struct CaseOut {
    std::vector<std::vector<std::vector<int>>> frames;  // per frame, per query sorted ids
    Stats stats;
    size_t bytes = 0;
    bool invariants = true;
};

static WorldSpec make_spec(int n, Dist dist, int active) {
    WorldSpec s; s.n = n; s.dist = dist; s.active_count = active; return s;
}

static CaseOut run_case(const WorldSpec& spec, Mode mode, double churn, int frames, int nq, u64 seed) {
    ActiveSet as(spec, mode);
    as.seed(seed);
    CaseOut out;
    std::vector<int> ids;
    for (int f = 0; f < frames; ++f) {
        as.begin_frame();
        const FrameWork fw = make_frame(spec, spec.dist, churn, seed, f, nq);
        for (size_t k = 0; k < fw.ids.size(); ++k) as.upsert(fw.ids[k], fw.newpos[k], 2u + (uint32_t)f);
        std::vector<std::vector<int>> row;
        for (const auto& c : fw.centers) {
            as.query(c, spec.radius, ids);
            row.push_back(ids);
        }
        out.frames.push_back(row);
    }
    out.stats = as.get_stats();
    out.bytes = as.bytes();
    std::string why;
    out.invariants = as.check_invariants(why);
    return out;
}

static bool same_frames(const CaseOut& a, const CaseOut& b) {
    if (a.frames.size() != b.frames.size()) return false;
    for (size_t f = 0; f < a.frames.size(); ++f) {
        if (a.frames[f].size() != b.frames[f].size()) return false;
        for (size_t q = 0; q < a.frames[f].size(); ++q)
            if (a.frames[f][q] != b.frames[f][q]) return false;
    }
    return true;
}

static uint64_t hash_ids(const std::vector<int>& ids) {
    uint64_t h = 1469598103934665603ULL;
    for (int id : ids) { h ^= (uint64_t)(id + 1); h *= 1099511628211ULL; }
    return h;
}

static std::string oracle_cases_json;   // built below
static std::string simload_json;

// ---- P01: direct scan equals brute force --------------------------------
static void p01() {
    WorldSpec sp = make_spec(256, Dist::Uniform, 128);
    ActiveSet as(sp, Mode::DirectScan);
    as.seed(12345);
    bool ok = true;
    Rng r(999);
    for (int f = 0; f < 5; ++f) {
        for (int k = 0; k < 20; ++k) {
            const int id = r.pick(128);
            as.upsert(id, pattern_pos(sp.dist, r, sp.domain), 2u + f);
        }
        for (int q = 0; q < 5; ++q) {
            const Vec3 c = query_center(sp.dist, r, sp.domain);
            std::vector<int> got, want;
            as.query(c, sp.radius, got);
            for (int id = 0; id < sp.n; ++id) {
                if (as.is_active(id) && dist2(as.position(id), c) <= sp.radius * sp.radius) want.push_back(id);
            }
            std::sort(want.begin(), want.end());
            if (got != want) ok = false;
        }
    }
    std::string why;
    rec("P01", "direct_scan == brute_force", ok && as.check_invariants(why),
        "n=" + std::to_string(sp.n) + " active=" + std::to_string(sp.active_count) + " queries=" +
        std::to_string(as.get_stats().queries) + " results=" + std::to_string(as.get_stats().results));
}

// ---- P02-P04: persistent / batch / adaptive equivalence -------------------
static void p02_p04() {
    for (int di = 0; di < 3; ++di) {
        const Dist d = (Dist)di;
        WorldSpec sp = make_spec(256, d, 128);
        const CaseOut direct = run_case(sp, Mode::DirectScan, 0.25, 5, 4, 777);
        const CaseOut pers = run_case(sp, Mode::Persistent, 0.25, 5, 4, 777);
        const CaseOut batch = run_case(sp, Mode::Batch, 0.25, 5, 4, 777);
        const CaseOut adapt = run_case(sp, Mode::Adaptive, 0.25, 5, 4, 777);
        const bool ok = same_frames(direct, pers) && same_frames(direct, batch) && same_frames(direct, adapt) &&
                        pers.invariants && batch.invariants && adapt.invariants;
        rec("P02_" + std::string(dist_name(d)), "all four strategies return identical ids",
            ok, "persistent moves=" + std::to_string(pers.stats.moves) + " swaps=" + std::to_string(pers.stats.swaps) +
            " batch rebuilds=" + std::to_string(batch.stats.rebuilds) + " adaptive switches=" +
            std::to_string(adapt.stats.mode_switches));
    }
}

// ---- P05: stale upsert and NaN/Inf refusal --------------------------------
static void p05() {
    WorldSpec sp = make_spec(64, Dist::Uniform, 64);
    ActiveSet as(sp, Mode::Persistent);
    as.seed(1);
    const Vec3 p0 = as.position(3);
    const uint32_t g0 = as.generation(3);
    const Vec3 pA{10.0, 20.0, 30.0}, pB{40.0, 50.0, 60.0};
    const bool up = as.upsert(3, pA, g0 + 5);
    const bool stale = as.upsert(3, pB, g0 + 4);
    const Vec3 after_stale = as.position(3);
    const uint32_t gen_after = as.generation(3);
    const bool same_gen = as.upsert(3, pB, g0 + 5);
    const bool nan_ref = as.upsert(3, Vec3{std::numeric_limits<double>::quiet_NaN(), 0.0, 0.0}, g0 + 9);
    const bool inf_ref = as.upsert(3, Vec3{std::numeric_limits<double>::infinity(), 0.0, 0.0}, g0 + 9);
    const bool bad_id = as.upsert(-1, pA, 1u);
    const bool ok = up && !stale && same_gen && !nan_ref && !inf_ref && !bad_id &&
                    after_stale.x == pA.x && after_stale.y == pA.y && after_stale.z == pA.z &&
                    gen_after == g0 + 5 && as.get_stats().stale == 1 && as.get_stats().refused == 3 &&
                    as.position(3).x == pB.x && as.generation(3) == g0 + 5;
    rec("P05", "stale upsert refused, NaN/Inf/bad id refused, equal gen accepted", ok,
        "stale=" + std::to_string(as.get_stats().stale) + " refused=" + std::to_string(as.get_stats().refused) +
        " gen=" + std::to_string(as.generation(3)));
}

// ---- P06: swap-remove invariants -----------------------------------------
static void p06() {
    bool ok = true;
    std::string detail;
    for (Mode m : {Mode::DirectScan, Mode::Persistent, Mode::Batch, Mode::Adaptive}) {
        WorldSpec sp = make_spec(256, Dist::Uniform, 200);
        ActiveSet as(sp, m);
        as.seed(42);
        Rng r(7);
        int removed = 0;
        for (int k = 0; k < 150; ++k) {
            const int id = r.pick(256);
            if (as.remove(id)) ++removed;
            if (k % 17 == 0) as.remove(255);
        }
        // re-add half of the removed ids with a higher generation
        for (int id = 0; id < 256; id += 2) as.upsert(id, pattern_pos(sp.dist, r, sp.domain), 10u);
        std::string why;
        const bool inv = as.check_invariants(why);
        const bool r1 = as.remove(254);
        const bool r2 = as.remove(254);   // second remove of an absent id must be refused
        const bool twice = r1 ? !r2 : true;
        // query equivalence against brute force
        bool eq = true;
        for (int q = 0; q < 10; ++q) {
            const Vec3 c = query_center(sp.dist, r, sp.domain);
            std::vector<int> got, want;
            as.query(c, sp.radius, got);
            for (int id = 0; id < sp.n; ++id)
                if (as.is_active(id) && dist2(as.position(id), c) <= sp.radius * sp.radius) want.push_back(id);
            std::sort(want.begin(), want.end());
            if (got != want) eq = false;
        }
        ok = ok && inv && twice && eq;
        detail += std::string(mode_name(m)) + ":removed=" + std::to_string(removed) + ",swaps=" +
                  std::to_string(as.get_stats().swaps) + ",abs=" + std::to_string(as.get_stats().removes_absent) +
                  ",inv=" + jb(inv) + " ";
    }
    rec("P06", "swap-remove: invariants, double remove refused, query == brute", ok, detail);
}

// ---- P07: adaptive hysteresis (no per-frame thrash) -----------------------
static void p07() {
    WorldSpec sp = make_spec(512, Dist::Uniform, 256);
    ActiveSet as(sp, Mode::Adaptive);
    as.seed(5);
    as.hi_ = 0.25; as.lo_ = 0.05; as.calm_needed_ = 4; as.min_batch_frames_ = 2;
    const int frames = 80;
    int naive_switch = 0;
    bool prev_batch = false;
    std::vector<int> modes;
    std::vector<int> ids;
    for (int f = 0; f < frames; ++f) {
        // high churn in blocks [10,20) and [40,50), calm otherwise
        const bool high = (f >= 10 && f < 20) || (f >= 40 && f < 50);
        const double churn = high ? 1.0 : 0.0;
        as.begin_frame();
        const FrameWork fw = make_frame(sp, sp.dist, churn, 5, f, 2);
        for (size_t k = 0; k < fw.ids.size(); ++k) as.upsert(fw.ids[k], fw.newpos[k], 2u + f);
        for (const auto& c : fw.centers) as.query(c, sp.radius, ids);
        const bool cur = as.adaptive_batch();
        if (cur != prev_batch) ++naive_switch;
        prev_batch = cur;
        modes.push_back(cur ? 1 : 0);
    }
    const int sw = (int)as.get_stats().mode_switches;
    // Adaptive must react (>= 2 switches: into batch and back) and must not
    // thrash: its switches <= naive crossings of the threshold.
    const bool reacted = sw >= 2;
    const bool bounded = sw <= naive_switch;
    const bool ends_persistent = !as.adaptive_batch();
    rec("P07", "adaptive hysteresis reacts and does not thrash", reacted && bounded && ends_persistent,
        "switches=" + std::to_string(sw) + " naive_crossings=" + std::to_string(naive_switch) +
        " final_batch=" + jb(as.adaptive_batch()) + " rebuilds=" + std::to_string(as.get_stats().rebuilds));
}

// ---- P08: active fractions 1/5/25/100% -----------------------------------
static void p08() {
    bool ok = true;
    std::string detail;
    for (int pct : {1, 5, 25, 100}) {
        WorldSpec sp = make_spec(400, Dist::Uniform, 400 * pct / 100);
        const CaseOut direct = run_case(sp, Mode::DirectScan, 0.10, 3, 3, 321);
        const CaseOut pers = run_case(sp, Mode::Persistent, 0.10, 3, 3, 321);
        const CaseOut batch = run_case(sp, Mode::Batch, 0.10, 3, 3, 321);
        const CaseOut adapt = run_case(sp, Mode::Adaptive, 0.10, 3, 3, 321);
        const bool eq = same_frames(direct, pers) && same_frames(direct, batch) && same_frames(direct, adapt);
        ok = ok && eq;
        detail += std::to_string(pct) + "%:res=" + std::to_string(direct.stats.results) +
                  ",bytes=" + std::to_string(pers.bytes) + " ";
    }
    rec("P08", "active fractions 1/5/25/100% equivalent", ok, detail);
}

// ---- P09: churn 0/1/5/10/100% x distributions -----------------------------
static void p09() {
    bool ok = true;
    std::string detail;
    const double churns[5] = {0.0, 0.01, 0.05, 0.10, 1.0};
    for (int di = 0; di < 3; ++di) {
        const Dist d = (Dist)di;
        for (double ch : churns) {
            WorldSpec sp = make_spec(200, d, 100);
            const CaseOut direct = run_case(sp, Mode::DirectScan, ch, 3, 3, 2026);
            const CaseOut pers = run_case(sp, Mode::Persistent, ch, 3, 3, 2026);
            const CaseOut batch = run_case(sp, Mode::Batch, ch, 3, 3, 2026);
            const CaseOut adapt = run_case(sp, Mode::Adaptive, ch, 3, 3, 2026);
            const bool eq = same_frames(direct, pers) && same_frames(direct, batch) && same_frames(direct, adapt) &&
                            pers.invariants && batch.invariants && adapt.invariants;
            if (!eq) ok = false;
            if (di == 0) detail += "churn=" + jn(ch) + ":pers_moves=" + std::to_string(pers.stats.moves) +
                                   ",batch_rebuilds=" + std::to_string(batch.stats.rebuilds) + " ";
        }
    }
    rec("P09", "churn 0/1/5/10/100% x uniform/cluster/corridor equivalent", ok, detail);
}

// ---- P10: memory accounting ----------------------------------------------
static void p10() {
    WorldSpec small = make_spec(256, Dist::Uniform, 256), big = make_spec(1024, Dist::Uniform, 1024);
    ActiveSet d1(small, Mode::DirectScan), p1(small, Mode::Persistent), b1(small, Mode::Batch), a1(small, Mode::Adaptive);
    ActiveSet p2(big, Mode::Persistent);
    d1.seed(1); p1.seed(1); b1.seed(1); a1.seed(1); p2.seed(1);
    const bool ok = d1.bytes() > 0 && p1.bytes() > d1.bytes() && p2.bytes() > p1.bytes() &&
                    a1.bytes() > 0 && b1.bytes() > 0 && p1.bytes() < 10 * 1024 * 1024;
    rec("P10", "memory accounting positive and grows with N", ok,
        "direct256=" + std::to_string(d1.bytes()) + " persistent256=" + std::to_string(p1.bytes()) +
        " batch256=" + std::to_string(b1.bytes()) + " adaptive256=" + std::to_string(a1.bytes()) +
        " persistent1024=" + std::to_string(p2.bytes()));
}

// ---- P11: role separation ARS / SAR / SIM-LOAD ---------------------------
static void p11() {
    // SIM-LOAD ladder up at 40 ms frames
    simload::Governor gov;
    for (int i = 0; i < 900; ++i) gov.feed_frame_ms(40.0);
    const int up_level = gov.level();
    const int up_trans = gov.transitions();
    // SAR observes the same overload but must not change the level
    sar::Observer obs;
    for (int i = 0; i < 900; ++i) {
        sar::Sample s; s.timestamp_s = i * 0.04; s.gpu_ms = 40.0; s.cpu_ms = 5.0; s.valid = true;
        obs.observe(s, i * 0.04 + 0.001);
    }
    const int after_obs = gov.level();
    // ARS: visual residency only
    ars::Residency res;
    for (int i = 0; i < 20; ++i) res.add(100.0 * i, 0.0, 0.0);
    res.tick(0, 0, 0, 0.3);
    const bool ok = up_level == 3 && up_trans >= 3 && after_obs == up_level && obs.latest_gpu_ms() == 40.0 &&
                    obs.accepted() > 0 && !obs.affects_policy() && !res.owns_physics() &&
                    res.count_tier(ars::Tier::Near) > 0;
    rec("P11", "ARS owns visual residency, SAR observes, SIM-LOAD budgets (no global owner)", ok,
        "simload_level=" + std::to_string(up_level) + " transitions=" + std::to_string(up_trans) +
        " after_sar=" + std::to_string(after_obs) + " sar_acc=" + std::to_string(obs.accepted()) +
        " ars_near=" + std::to_string(res.count_tier(ars::Tier::Near)) + " contracts=" +
        std::to_string(role_contracts().size()));
}

// ---- P12: SIM-LOAD formulas ----------------------------------------------
static void p12() {
    const int b0 = simload::Governor::liquid_step_budget(0, 0.0, 0.016, false);
    const int b1 = simload::Governor::liquid_step_budget(1, 0.0, 0.016, false);
    const int b2 = simload::Governor::liquid_step_budget(2, 0.0, 0.016, false);
    const int b2a = simload::Governor::liquid_step_budget(2, 0.04, 0.016, true);   // >= 2 frames -> tier 1 -> 6
    const int b2b = simload::Governor::liquid_step_budget(2, 0.14, 0.016, true);   // >= 8 frames -> tier 0 -> 12
    const int bad = simload::Governor::liquid_step_budget(5, 0.0, 0.016, false);
    const int bad2 = simload::Governor::liquid_step_budget(0, -1.0, 0.016, false);
    const int caps_l0 = simload::Governor::cap_local(0, 512), caps_l1 = simload::Governor::cap_local(1, 512),
              caps_l2 = simload::Governor::cap_local(2, 512);
    const double vfx0 = simload::Governor::vfx_cap_scale(0), vfx2 = simload::Governor::vfx_cap_scale(2);
    const int chips = simload::Governor::available_cut_chips(0, 243, 250);  // clamp(5,0,2)=2
    const int chips2 = simload::Governor::available_cut_chips(2, 248, 250); // clamp(0,0,0)=0
    const bool ok = b0 == 12 && b1 == 6 && b2 == 3 && b2a == 6 && b2b == 12 && bad == 0 && bad2 == 0 &&
                    caps_l0 == 512 && caps_l1 == 256 && caps_l2 == 128 && vfx0 == 1.0 && vfx2 == 0.5 &&
                    chips == 2 && chips2 == 0;
    rec("P12", "SIM-LOAD: LiquidStepBudget, caps ladder, VFX scale, cut chips", ok,
        "budget=" + std::to_string(b0) + "/" + std::to_string(b1) + "/" + std::to_string(b2) +
        " age2=" + std::to_string(b2a) + " age8=" + std::to_string(b2b) + " caps=" + std::to_string(caps_l0) +
        "/" + std::to_string(caps_l1) + "/" + std::to_string(caps_l2) + " chips=" + std::to_string(chips));
}

// ---- P13: SIM-LOAD hysteresis down ---------------------------------------
static void p13() {
    simload::Governor gov;
    for (int i = 0; i < 600; ++i) gov.feed_frame_ms(40.0);
    const int lvl_up = gov.level();
    for (int i = 0; i < 2400; ++i) gov.feed_frame_ms(16.0);
    const int lvl_down = gov.level();
    // p95 of a fixed sample set: nearest rank
    simload::Governor g2;
    for (int i = 0; i < 8; ++i) g2.feed_frame_ms(10.0 + i);  // 10..17 -> p95 nearest-rank idx ceil(0.95*8)-1=7 -> 17
    const bool ok = lvl_up >= 2 && lvl_down == 0 && g2.last_p95_ms() == 17.0;
    rec("P13", "SIM-LOAD hysteresis up/down and p95 nearest-rank", ok,
        "up=" + std::to_string(lvl_up) + " down=" + std::to_string(lvl_down) + " p95=" + jn(g2.last_p95_ms()) +
        " transitions=" + std::to_string(gov.transitions()));
}

// ---- P14: ARS hysteresis / dwell / budget --------------------------------
static void p14() {
    ars::Residency res;
    const int e0 = res.add(1000.0, 0.0, 0.0);   // Near
    const int e1 = res.add(3100.0, 0.0, 0.0);   // within Near*h (3450) -> stays Near once there
    const int e2 = res.add(5000.0, 0.0, 0.0);   // Mid
    const int e3 = res.add(12000.0, 0.0, 0.0);  // Far
    const int e4 = res.add(20000.0, 0.0, 0.0);  // None
    const int t0 = res.tick(0, 0, 0, 0.1);      // dwell not reached: no transition
    const int t1 = res.tick(0, 0, 0, 0.1);      // now dwell reached
    const bool dwell_ok = (t0 == 0 && t1 > 0);
    // move e1 to 3500 (> Near*1.15) and let it transition to Mid after dwell
    // (Residency positions are private; add a new entity instead at 3500 after Near)
    ars::Residency r2;
    r2.add(1000.0, 0.0, 0.0);
    r2.tick(0, 0, 0, 0.3);
    const bool near_ok = r2.count_tier(ars::Tier::Near) == 1;
    ars::Residency r3;
    for (int i = 0; i < 300; ++i) r3.add(1000.0, 0.0, 0.0);
    for (int i = 0; i < 5; ++i) r3.tick(0, 0, 0, 0.3);
    const bool budget_ok = r3.count_tier(ars::Tier::Near) <= 256;
    const bool ok = dwell_ok && near_ok && budget_ok && !res.owns_physics();
    rec("P14", "ARS dwell, tier assignment, Near budget, visual-only", ok,
        "tick0=" + std::to_string(t0) + " tick1=" + std::to_string(t1) + " near=" +
        std::to_string(r3.count_tier(ars::Tier::Near)) + " budget=256");
}

// ---- P15: SAR bounded queue / stale / invalid ----------------------------
static void p15() {
    sar::Observer o;
    bool ok = true;
    for (int i = 0; i < 100; ++i) {
        sar::Sample s; s.timestamp_s = 1.0 + i * 0.001; s.gpu_ms = 10.0; s.cpu_ms = 2.0; s.valid = true;
        if (!o.observe(s, 1.0 + i * 0.001 + 0.0005)) ok = false;
    }
    const int size_after = o.size();
    sar::Sample bad; bad.timestamp_s = 2.0; bad.gpu_ms = -1.0; bad.valid = true;  // negative gpu -> reject
    const bool rej = !o.observe(bad, 2.0);
    sar::Sample stale; stale.timestamp_s = 0.0; stale.gpu_ms = 10.0; stale.cpu_ms = 1.0; stale.valid = true;
    const bool st = !o.observe(stale, 5.0);  // age 5 s > 2 s
    sar::Sample dup; dup.timestamp_s = 1.0 + 99 * 0.001; dup.gpu_ms = 11.0; dup.cpu_ms = 2.0; dup.valid = true;
    const bool du = !o.observe(dup, 1.2);  // same timestamp as latest -> reject
    const bool okall = ok && size_after == sar::Observer::MaxQueue && rej && st && du && !o.affects_policy();
    rec("P15", "SAR bounded queue 64, invalid/stale/duplicate rejected, no policy effect", okall,
        "size=" + std::to_string(size_after) + " acc=" + std::to_string(o.accepted()) + " rej=" +
        std::to_string(o.rejected()) + " stale=" + std::to_string(o.stale()) + " latest_gpu=" + jn(o.latest_gpu_ms()));
}

// ---- P16: edge cases -----------------------------------------------------
static void p16() {
    WorldSpec zero = make_spec(0, Dist::Uniform, 0);
    ActiveSet z(zero, Mode::Persistent);
    z.seed(1);
    std::vector<int> out;
    z.query(Vec3{0, 0, 0}, 10.0, out);
    std::string zwhy;
    const bool empty_ok = out.empty() && z.bytes() > 0 && z.check_invariants(zwhy) == true;
    WorldSpec sp = make_spec(16, Dist::Uniform, 0);
    ActiveSet a(sp, Mode::Adaptive);
    a.seed(1);
    a.query(Vec3{0, 0, 0}, 10.0, out);
    const bool inactive_ok = out.empty() && a.get_stats().results == 0;
    // radius 0 query returns only exact match
    WorldSpec sp2 = make_spec(4, Dist::Uniform, 4);
    ActiveSet b(sp2, Mode::Persistent);
    b.seed(1);
    b.upsert(0, Vec3{50.0, 50.0, 50.0}, 2u);
    std::vector<int> r0;
    b.query(Vec3{50.0, 50.0, 50.0}, 0.0, r0);
    const bool zero_radius_ok = r0.size() == 1 && r0[0] == 0;
    // huge coordinates
    const bool huge = b.upsert(1, Vec3{1e12, -1e12, 1e12}, 2u);
    b.query(Vec3{1e12, -1e12, 1e12}, 1.0, r0);
    const bool huge_ok = huge && r0.size() == 1 && r0[0] == 1;
    rec("P16", "edge: n=0, active=0, radius 0, huge coordinates", empty_ok && inactive_ok && zero_radius_ok && huge_ok,
        "empty=" + jb(empty_ok) + " inactive=" + jb(inactive_ok) + " r0=" + jb(zero_radius_ok) + " huge=" + jb(huge_ok));
}

// ---- P17: determinism across repeats -------------------------------------
static void p17() {
    WorldSpec sp = make_spec(512, Dist::Cluster, 256);
    bool ok = true;
    std::string detail;
    for (Mode m : {Mode::DirectScan, Mode::Persistent, Mode::Batch, Mode::Adaptive}) {
        const CaseOut a = run_case(sp, m, 0.10, 4, 3, 909);
        const CaseOut b = run_case(sp, m, 0.10, 4, 3, 909);
        const bool eq = same_frames(a, b) && a.stats.results == b.stats.results && a.stats.rebuilds == b.stats.rebuilds &&
                        a.stats.mode_switches == b.stats.mode_switches;
        ok = ok && eq;
        detail += std::string(mode_name(m)) + "=" + jb(eq) + " ";
    }
    rec("P17", "determinism: same seed -> same ids and stats for every strategy", ok, detail);
}

// ---- P18: SIM-LOAD p95 window bound --------------------------------------
static void p18() {
    simload::Governor g;
    for (int i = 0; i < 2000; ++i) g.feed_frame_ms(10.0);
    const bool bounded = g.sample_count() <= simload::Governor::MaxWindowSamples;
    const bool under = g.level() == 0 && g.transitions() == 0;
    // overloaded by grains (above 90% of DATA cap) without slow frames
    simload::Governor g2;
    g2.set_data_cap(512);
    g2.set_grains(462);  // 462 > round(0.9*512) = 461
    for (int i = 0; i < 900; ++i) g2.feed_frame_ms(10.0);
    const bool grain_trigger = g2.level() > 0;
    rec("P18", "SIM-LOAD p95 window bounded, calm stays 0, grain pressure trigger works",
        bounded && under && grain_trigger,
        "samples=" + std::to_string(g.sample_count()) + " level=" + std::to_string(g.level()) +
        " grain_level=" + std::to_string(g2.level()));
}

// ---- P19: read-only query equals normal query -----------------------------
static void p19() {
    WorldSpec sp = make_spec(300, Dist::Uniform, 150);
    ActiveSet as(sp, Mode::Persistent);
    as.seed(17);
    Rng r(4);
    for (int k = 0; k < 50; ++k) as.upsert(r.pick(150), pattern_pos(sp.dist, r, sp.domain), 2u);
    bool ok = true;
    for (int q = 0; q < 10; ++q) {
        const Vec3 c = query_center(sp.dist, r, sp.domain);
        std::vector<int> a, b;
        as.query(c, sp.radius, a);
        as.query_ro(c, sp.radius, b);
        if (a != b) ok = false;
    }
    rec("P19", "read-only query (thread-safe path) equals normal query", ok, "queries=10");
}


// ---- P20: adaptive with many queries per frame (no intra-frame thrash) ----
static void p20() {
    WorldSpec sp = make_spec(256, Dist::Uniform, 128);
    ActiveSet as(sp, Mode::Adaptive);
    as.seed(2026);
    as.hi_ = 0.25; as.lo_ = 0.05; as.calm_needed_ = 4; as.min_batch_frames_ = 2;
    std::vector<int> ids;
    int switches_high = 0;
    // 6 frames at 100% churn, 8 queries per frame
    for (int f = 0; f < 6; ++f) {
        as.begin_frame();
        const FrameWork fw = make_frame(sp, sp.dist, 1.0, 2026, f, 8);
        for (size_t k = 0; k < fw.ids.size(); ++k) as.upsert(fw.ids[k], fw.newpos[k], 2u + (uint32_t)f);
        for (const auto& c : fw.centers) {
            as.query(c, sp.radius, ids);
            if (!as.adaptive_batch()) ++switches_high;
        }
    }
    const int total_after_up = (int)as.get_stats().mode_switches;
    const bool in_batch = as.adaptive_batch();
    // 12 calm frames: must return to persistent once (4 calm frames, min 2 batch frames)
    for (int f = 0; f < 12; ++f) {
        as.begin_frame();
        const FrameWork fw = make_frame(sp, sp.dist, 0.0, 2026, 100 + f, 8);
        for (const auto& c : fw.centers) as.query(c, sp.radius, ids);
    }
    const int total = (int)as.get_stats().mode_switches;
    // High block: one switch into batch, no switch back while churn stays 1;
    // calm block: one switch back -> total 2.
    const bool ok = in_batch && switches_high == 0 && total_after_up == 1 && total == 2 && !as.adaptive_batch();
    rec("P20", "adaptive: 8 queries/frame at 100% churn switches once, calm returns once", ok,
        "switches_after_high=" + std::to_string(total_after_up) + " stayed_batch=" + jb(in_batch) +
        " total_switches=" + std::to_string(total) + " final_batch=" + jb(as.adaptive_batch()) +
        " batch_queries=" + std::to_string(as.get_stats().batch_queries));
}
// ---- P20: build oracle inputs for active cases ----------------------------
static void build_oracle_inputs() {
    std::ofstream o("__ORACLE__");
    o << "{\n \"stage\": \"05_PERFORMANCE\",\n \"active_cases\": [\n";
    bool first = true;
    for (int di = 0; di < 3; ++di) {
        const Dist d = (Dist)di;
        WorldSpec sp = make_spec(64, d, 32);
        ActiveSet as(sp, Mode::DirectScan);
        as.seed(12345);
        // export initial positions
        if (!first) o << ",\n";
        first = false;
        o << "  {\"dist\": \"" << dist_name(d) << "\", \"n\": " << sp.n << ", \"active\": " << sp.active_count
          << ", \"radius\": " << jn(sp.radius) << ", \"domain\": " << jn(sp.domain) << ", \"seed\": 12345,\n";
        o << "   \"init\": [";
        for (int i = 0; i < sp.n; ++i) {
            const Vec3& p = as.position(i);
            o << (i ? "," : "") << "[" << jn(p.x) << "," << jn(p.y) << "," << jn(p.z) << "]";
        }
        o << "],\n   \"frames\": [\n";
        const int frames = 3, nq = 2;
        const double churn = 0.25;
        for (int f = 0; f < frames; ++f) {
            const FrameWork fw = make_frame(sp, sp.dist, churn, 12345, f, nq);
            std::vector<std::pair<int, Vec3>> ups;
            for (size_t k = 0; k < fw.ids.size(); ++k) {
                as.upsert(fw.ids[k], fw.newpos[k], 2u + (uint32_t)f);
                ups.push_back({fw.ids[k], fw.newpos[k]});
            }
            std::vector<int> ids;
            std::vector<std::pair<double, std::pair<uint64_t, int>>> qout;
            for (const auto& c : fw.centers) {
                as.query(c, sp.radius, ids);
                qout.push_back({0.0, {hash_ids(ids), (int)ids.size()}});
                // store center separately below
            }
            o << "    {\"frame\": " << f << ", \"updates\": [";
            for (size_t k = 0; k < ups.size(); ++k)
                o << (k ? "," : "") << "[" << ups[k].first << "," << jn(ups[k].second.x) << "," << jn(ups[k].second.y)
                  << "," << jn(ups[k].second.z) << "]";
            o << "], \"queries\": [";
            for (size_t k = 0; k < fw.centers.size(); ++k) {
                const auto& c = fw.centers[k];
                o << (k ? "," : "") << "{\"center\": [" << jn(c.x) << "," << jn(c.y) << "," << jn(c.z) << "], \"count\": "
                  << qout[k].second.second << ", \"hash\": " << qout[k].second.first << "}";
            }
            o << "]}" << (f + 1 < frames ? "," : "") << "\n";
        }
        o << "   ]}";
    }
    o << "\n ],\n";
    // simload cases
    struct Seg { double ms; int count; };
    struct SC { std::string name; std::vector<Seg> segs; };
    std::vector<SC> cases = {
        {"up40", {{40.0, 600}}},
        {"calm16", {{16.0, 600}}},
        {"up40_down16", {{40.0, 600}, {16.0, 2400}}},
        {"mixed", {{40.0, 200}, {16.0, 300}, {40.0, 200}}},
    };
    o << " \"simload_cases\": [\n";
    for (size_t ci = 0; ci < cases.size(); ++ci) {
        simload::Governor g;
        std::vector<double> series;
        for (const auto& sg : cases[ci].segs)
            for (int i = 0; i < sg.count; ++i) { g.feed_frame_ms(sg.ms); series.push_back(sg.ms); }
        if (ci) o << ",\n";
        o << "  {\"name\": \"" << cases[ci].name << "\", \"segments\": [";
        for (size_t si = 0; si < cases[ci].segs.size(); ++si)
            o << (si ? "," : "") << "{\"ms\": " << jn(cases[ci].segs[si].ms) << ", \"count\": " << cases[ci].segs[si].count
              << "}";
        o << "], \"level\": " << g.level() << ", \"transitions\": " << g.transitions() << ", \"p95\": "
          << jn(g.last_p95_ms()) << ", \"samples\": " << g.sample_count() << "}";
    }
    o << "\n ],\n";
    o << " \"budget\": [{\"load\": 0, \"debt\": 0, \"frame\": 0.016, \"age\": false, \"out\": 12},"
         "{\"load\": 1, \"debt\": 0, \"frame\": 0.016, \"age\": false, \"out\": 6},"
         "{\"load\": 2, \"debt\": 0, \"frame\": 0.016, \"age\": false, \"out\": 3},"
         "{\"load\": 2, \"debt\": 0.04, \"frame\": 0.016, \"age\": true, \"out\": 6},"
         "{\"load\": 2, \"debt\": 0.14, \"frame\": 0.016, \"age\": true, \"out\": 12}],\n";
    o << " \"roles\": [\"ARS owns visual residency only\", \"SAR observes only\", \"SIM-LOAD owns the simulation budget\"]\n}\n";
    o.close();
}

int main(int argc, char** argv) {
    p01(); p02_p04(); p05(); p06(); p07(); p08(); p09(); p10(); p11(); p12(); p13(); p14(); p15(); p16();
    p17(); p18(); p19(); p20();
    // write oracle inputs
    const std::string oracle_path = argc > 2 ? argv[2] : "oracle-inputs.json";
    std::string dummy;
    {
        // write to a temp name then rename through simple ofstream (build function uses __ORACLE__)
        std::ofstream touch("__ORACLE__");
        touch.close();
        build_oracle_inputs();
    }
    if (argc > 2) move_file("__ORACLE__", oracle_path);
    else std::remove("__ORACLE__");
    if (argc > 1) {
        std::ofstream o(argv[1]);
        o << "{\n \"stage\": \"05_PERFORMANCE\",\n \"tests\": [\n";
        for (size_t i = 0; i < g_rows.size(); ++i)
            o << "  {\"id\": \"" << esc(g_rows[i].id) << "\", \"name\": \"" << esc(g_rows[i].name)
              << "\", \"verdict\": \"" << g_rows[i].verdict << "\", \"detail\": \"" << esc(g_rows[i].detail) << "\"}"
              << (i + 1 < g_rows.size() ? "," : "") << "\n";
        o << " ],\n \"pass\": " << g_pass << ",\n \"fail\": " << g_fail << ",\n";
        o << " \"roles\": [";
        const auto rc = role_contracts();
        for (size_t i = 0; i < rc.size(); ++i) o << (i ? "," : "") << "\"" << esc(rc[i]) << "\"";
        o << "]\n}\n";
    }
    std::printf("TOTAL %d: PASS %d FAIL %d\n", g_pass + g_fail, g_pass, g_fail);
    return g_fail ? 1 : 0;
}
