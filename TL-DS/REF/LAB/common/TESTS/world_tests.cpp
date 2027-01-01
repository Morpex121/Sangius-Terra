// GRAND-CONVERGENCE-HAIKU-1 . 07_WORLD . TESTS/world_tests.cpp
// MODEL_ONLY standalone suite W01..W29 + oracle case export.
// usage: world_tests <out.json> <oracle-dir>
#include "world_core.hpp"
#include "world_gen.hpp"
#include "world_snapshot.hpp"
#include "world_remote.hpp"
#include "world_step.hpp"
#include "world_econ.hpp"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

using namespace w7;
namespace fs = std::filesystem;

static std::vector<std::string> g_id, g_name, g_verdict, g_detail;
static void rec(const std::string& id, const std::string& name, bool ok, const std::string& detail) {
    g_id.push_back(id); g_name.push_back(name); g_verdict.push_back(ok ? "PASS" : "FAIL"); g_detail.push_back(detail);
}
static void write_text(const std::string& path, const std::string& s) {
    std::error_code ec; fs::create_directories(fs::path(path).parent_path(), ec);
    std::ofstream f(path, std::ios::binary); f << s;
}

static WorldState make_state(u64 seed) {
    WorldState s; s.version = 2; s.seed = seed; s.tick = 0;
    for (int i = 0; i < 6; ++i) {
        WorldObject o; o.id = seed * 100 + static_cast<u64>(i); o.region = 1000 + i; o.x = i * 16; o.y = -i * 16;
        o.kind = i % 2; o.qty = 10 + i * 5;
        s.objects[o.id] = o;
    }
    s.resources["biomass"] = 0; s.resources["stone"] = 0; s.resources["deficit"] = 0;
    return s;
}

static std::string g_oracle_dir;

static void w01() {
    ChunkGen g(12345); auto a = g.gen(3, -7); auto b = g.gen(3, -7); auto c = g.gen(4, -7); auto d = g.gen(3, -6);
    bool same = a.digest == b.digest && a.water == b.water && a.ore == b.ore && a.biomass == b.biomass;
    bool coord_sensitive = a.digest != c.digest && a.digest != d.digest &&
                           (a.water != c.water || a.ore != c.ore || a.biomass != c.biomass);
    rec("W01", "chunk determinism: same seed/coord identical; different coords differ",
        same && coord_sensitive && a.digest != 0, hex64(a.digest) + " vs " + hex64(c.digest));
}
static void w02() {
    ChunkGen g1(1), g2(2); auto a = g1.gen(0, 0), b = g2.gen(0, 0);
    rec("W02", "different seeds produce different chunk digests", a.digest != b.digest, hex64(a.digest) + " vs " + hex64(b.digest));
}
static void w03() {
    ChunkGen g(777); std::vector<Chunk> v;
    for (int y = 0; y < 8; ++y) for (int x = 0; x < 8; ++x) v.push_back(g.gen(x, y));
    std::vector<Chunk> rev = v; std::reverse(rev.begin(), rev.end());
    auto sh = ChunkGen::shuffle_det(v, 42);
    u64 f0 = ChunkGen::fold(v, 777), f1 = ChunkGen::fold(rev, 777), f2 = ChunkGen::fold(sh, 777);
    rec("W03", "fold is order-independent (forward/reverse/shuffled)", f0 == f1 && f0 == f2 && f0 != 0,
        hex64(f0) + " " + hex64(f1) + " " + hex64(f2));
}
static void w04() {
    int r0 = ChunkGen::region_of(0, 0), r1 = ChunkGen::region_of(7, 7), r2 = ChunkGen::region_of(8, 0), r3 = ChunkGen::region_of(-1, -1);
    rec("W04", "region_of maps 8x8 chunk blocks to one region (floor division, negatives)",
        r0 == r1 && r0 != r2 && r3 != r0 && ChunkGen::region_of(-8, -8) != r0, std::to_string(r0) + "," + std::to_string(r2) + "," + std::to_string(r3));
}
static void w05() {
    auto s = make_state(9);
    std::string c1 = canonical_state(s), c2 = canonical_state(s);
    rec("W05", "canonical serialization and state digest are stable", c1 == c2 && state_digest(s) == state_digest(s), hex64(state_digest(s)));
}
static void w06() {
    auto live = make_state(11); std::vector<LedgerEvent> log;
    for (int i = 0; i < 10; ++i) {
        LedgerEvent e; e.id = 100 + static_cast<u64>(i); e.tick = 1 + i; e.cause = 0; e.type = (i % 2 == 0) ? "harvest" : "transfer";
        e.obj = 1100 + static_cast<u64>(i % 6); e.region = 1000 + (i % 3); e.amount = 3;
        if (apply_event(live, e)) log.push_back(e);
    }
    auto replayed = replay(make_state(11), log);
    bool same = state_digest(live) == state_digest(replayed) && live.tick == replayed.tick;
    rec("W06", "replay of the ledger reproduces the live state digest", same && log.size() == 10, hex64(state_digest(live)) + " vs " + hex64(state_digest(replayed)));
}
static WorldState make_v1(u64 seed) {
    WorldState s = make_state(seed); s.version = 1; s.replay_ticks.clear();
    for (int i = 0; i < 5; ++i) {
        LedgerEvent e; e.id = 500 + static_cast<u64>(i); e.tick = 10 + i * 3; e.cause = 0; e.type = "transfer";
        e.obj = seed * 100 + static_cast<u64>(i); e.region = 1000 + i; e.amount = 0;
        s.events.push_back(e);
    }
    return s;
}
static void w07() {
    auto v1 = make_v1(21); auto a = migrate(v1), b = migrate(v1);
    rec("W07", "migration v1->v2 is deterministic and fills the replay watermark", a.version == 2 && canonical_state(a) == canonical_state(b) && a.replay_ticks.size() == 5,
        hex64(state_digest(a)));
}
static void w08() {
    auto once = migrate(make_v1(22)); auto twice = migrate(once);
    rec("W08", "migration is idempotent (second pass is byte-identical)", canonical_state(once) == canonical_state(twice) && !once.events.empty(),
        hex64(state_digest(once)) + " == " + hex64(state_digest(twice)));
}
static void w09() {
    auto v1 = make_v1(23); auto v2 = migrate(v1);
    bool same = v1.objects.size() == v2.objects.size() && v1.events.size() == v2.events.size() &&
                v1.resources.size() == v2.resources.size();
    bool totals = true;
    for (const auto& kv : v1.objects) if (v2.objects.at(kv.first).qty != kv.second.qty) totals = false;
    rec("W09", "migration preserves objects, resources and event count", same && totals,
        "obj=" + std::to_string(v2.objects.size()) + " ev=" + std::to_string(v2.events.size()));
}
static void w10() {
    WorldRegions wr(31); for (int i = 0; i < 6; ++i) { WorldObject o; o.id = 700 + i; o.region = 1000 + i; o.qty = 5; wr.add_object(o); }
    for (int i = 0; i < 3; ++i) { WorldObject o; o.id = 750 + i; o.region = 1000; o.qty = 3; wr.add_object(o); }
    u64 before = wr.digest(); int live_before = wr.live_object_count();
    std::string why;
    bool d = wr.deactivate(1000, &why);
    int remote_count = wr.remote_object_count();
    int live_remote = wr.live_object_count();
    bool live_map_cleared = wr.regions().count(1000) && wr.regions().at(1000).objects.empty() &&
                            !wr.regions().at(1000).active && !wr.regions().at(1000).blob.empty();
    bool a = wr.activate(1000, &why);
    rec("W10", "active->remote->active round trip is byte exact, live map cleared, objects preserved",
        d && a && live_map_cleared && wr.digest() == before && wr.live_object_count() == live_before &&
        remote_count == 4 && live_remote == live_before - 4,
        "before=" + hex64(before) + " after=" + hex64(wr.digest()) + " remote=" + std::to_string(remote_count));
}
static void w11() {
    WorldRegions wr(32); WorldObject o; o.id = 1; o.region = 1000; o.qty = 1; std::string why;
    bool first = wr.add_object(o, &why);
    o.region = 1001;
    bool second = wr.add_object(o, &why);
    rec("W11", "duplicate object id is rejected across regions", first && !second && why == "DUPLICATE_OBJECT" && wr.object_count() == 1, why);
}
static void w12() {
    WorldRegions wr(33);
    for (int r = 0; r < 2; ++r) for (int i = 0; i < 3; ++i) { WorldObject o; o.id = 10 + r * 10 + i; o.region = 1000 + r; o.qty = 2; wr.add_object(o); }
    int total_before = wr.object_count();
    std::string why; auto r = wr.transfer(10, 1001, "k1", &why);
    rec("W12", "object transfer moves exactly one object between regions", r.ok && wr.region_of(10) == 1001 && wr.object_count() == total_before && wr.transfers() == 1, r.status);
}
static void w13() {
    WorldRegions wr(34); WorldObject o; o.id = 5; o.region = 1000; wr.add_object(o);
    o.id = 6; o.region = 1001; wr.add_object(o);
    std::string why; auto a = wr.transfer(5, 1001, "idem-1", &why); u64 d1 = wr.digest();
    auto b = wr.transfer(5, 1001, "idem-1", &why); u64 d2 = wr.digest();
    rec("W13", "retried transfer with the same idempotency key is a no-op", a.ok && b.ok && d1 == d2 && wr.transfers() == 1 && wr.dup_retries() == 1,
        "transfers=" + std::to_string(wr.transfers()) + " dup=" + std::to_string(wr.dup_retries()));
}
static void w14() {
    WorldState s = make_state(41); LedgerEvent e; e.id = 1; e.tick = 5; e.type = "spawn"; e.obj = 900; e.region = 1000; e.amount = 4;
    std::string why1, why2;
    bool a = apply_event(s, e, &why1); u64 d1 = state_digest(s);
    bool b = apply_event(s, e, &why2); u64 d2 = state_digest(s);
    rec("W14", "duplicate ledger event is rejected and state is unchanged", a && !b && why2 == "DUPLICATE" && d1 == d2, why2);
}
static void w15() {
    WorldState s = make_state(42); std::string why;
    LedgerEvent cause; cause.id = 1; cause.tick = 20; cause.type = "spawn"; cause.obj = 950; cause.region = 1000; cause.amount = 1;
    apply_event(s, cause, &why);
    LedgerEvent eff; eff.id = 2; eff.tick = 10; eff.cause = 1; eff.type = "transfer"; eff.obj = 4200; eff.region = 1001; eff.amount = 0;
    bool r = apply_event(s, eff, &why);
    rec("W15", "event caused by a later event is rejected (no causes from the future)", !r && why == "FUTURE_CAUSE", why);
}
static void w16() {
    WorldState s = make_state(43); std::string why;
    LedgerEvent eff; eff.id = 2; eff.tick = 10; eff.cause = 999; eff.type = "transfer"; eff.obj = 4300; eff.region = 1001; eff.amount = 0;
    bool r = apply_event(s, eff, &why);
    rec("W16", "event with unknown cause is rejected", !r && why == "UNKNOWN_CAUSE", why);
}
static void w17() {
    WorldState s = make_state(44); std::string why;
    LedgerEvent e1; e1.id = 1; e1.tick = 1; e1.type = "harvest"; e1.obj = 4400; e1.region = 1000; e1.amount = 3;
    apply_event(s, e1, &why);
    i64 after_first = s.resources["biomass"];
    i64 qty = s.objects[4400].qty;
    LedgerEvent e2; e2.id = 2; e2.tick = 2; e2.type = "harvest"; e2.obj = 4400; e2.region = 1000; e2.amount = 1000;
    apply_event(s, e2, &why);
    i64 deficit = s.resources["deficit"];
    // conservation: harvested biomass + remaining object qty == initial qty (10)
    bool cons = after_first == 3 && qty == 7 && s.objects[4400].qty == 0 && s.resources["biomass"] == 10 && deficit == 993;
    rec("W17", "resource ledger conserves mass; overdraw is clamped and counted as deficit", cons,
        "bio=" + i64s(s.resources["biomass"]) + " deficit=" + i64s(deficit));
}
static void w18() {
    SimState st; st.resource = 100; st.population = 50;
    SimRates r; r.produce_per_day = 7; r.consume_milli_per_pop = 900; r.growth_milli = 6;
    std::vector<SimEvent> evs = {{1, 1, +50, "gift"}, {777, 2, -120, "shock"}, {3000, 3, +30, "gift"}};
    auto a = run_fixed_step(st, r, 3650, evs), b = run_event_driven(st, r, 3650, evs);
    rec("W18", "event-driven equals fixed-step on a 3650-day horizon with rare events", sim_equal(a, b),
        sim_summary(a) + " | " + sim_summary(b));
}
static void w19() {
    SimState st; st.resource = 500; st.population = 40;
    SimRates r; r.produce_per_day = 3; r.consume_milli_per_pop = 500; r.growth_milli = 4;
    std::vector<SimEvent> evs = {{1, 1, +10, "start"}, {3650, 2, -5, "end"}};
    auto a = run_fixed_step(st, r, 3650, evs), b = run_event_driven(st, r, 3650, evs);
    // long pause segment: 1000 days with no events matches the batched advance
    SimState p0 = st; p0.day = 0; SimState p1 = p0;
    advance_days(p0, r, 1000);
    { i64 cur = 0; (void)cur; SimState q = p1; advance_days(q, r, 400); advance_days(q, r, 600); p1 = q; }
    bool pause_ok = sim_equal(p0, p1);
    rec("W19", "long pause with no events equals batched advance; endpoints match fixed-step", sim_equal(a, b) && pause_ok && a.events_applied == 2,
        sim_summary(a));
}
static void w20() {
    WorldRegions wr(55);
    const int kRegions = 200;
    for (int r = 0; r < kRegions; ++r) {
        for (int i = 0; i < 2; ++i) { WorldObject o; o.id = static_cast<u64>(r) * 10 + i; o.region = 2000 + r; o.qty = 4; wr.add_object(o); }
    }
    u64 before = wr.digest(); int live_before = wr.live_object_count();
    for (int r = 0; r < kRegions; ++r) { std::string why; wr.deactivate(2000 + r, &why); }
    ActivationQueue q(16);
    int next = 0;
    while (next < kRegions || q.pending() > 0) {
        while (next < kRegions && q.submit(2000 + next, "act|" + std::to_string(2000 + next))) next++;
        q.drain(wr, 7);
    }
    // duplicate submissions must be absorbed, not counted twice
    for (int r = 0; r < 10; ++r) q.submit(2000 + r, "act|" + std::to_string(2000 + r));
    i64 bp = q.backpressure();
    bool ok = q.activated() == kRegions && bp > 0 && q.high_water() <= 16 && q.duplicates() == 10 &&
              wr.digest() == before && wr.live_object_count() == live_before && wr.remote_object_count() == 0;
    rec("W20", "mass return of 200 regions: bounded queue, backpressure counted, all activated, no duplicates",
        ok, "activated=" + i64s(q.activated()) + " bp=" + i64s(bp) + " hw=" + std::to_string(q.high_water()) +
            " dup=" + i64s(q.duplicates()) + " pending=" + std::to_string(q.pending()));
}
static void w21() {
    WorldRegions wr(56); WorldObject o; o.id = 42; o.region = 3000; wr.add_object(o);
    o.id = 43; o.region = 3001; wr.add_object(o);
    // two conflicting moves of object 42 at tick 100 in non-sorted call order
    std::string why;
    auto first = wr.resolve_move(42, 3001, 100, /*event_id=*/7, &why);
    auto second = wr.resolve_move(42, 3002, 100, /*event_id=*/3, &why);
    // sorting by (tick,id): id3 would run first in the canonical order; ensure
    // resolution is deterministic and the conflict is counted exactly once
    rec("W21", "same-tick conflicting transfers resolve deterministically (conflict counted, no duplicate)",
        first.status == "CONFLICT" || second.status == "CONFLICT" ? wr.conflicts() == 1 && wr.object_count() == 2 && wr.region_of(42) == 3001
        : false, "first=" + first.status + " second=" + second.status + " conflicts=" + std::to_string(wr.conflicts()) +
                 " region=" + std::to_string(wr.region_of(42)));
}
static void w22() {
    Empire life; life.name = "Life"; life.is_life = true; life.biomass = 2000; life.stone = 50; life.population = 100;
    Empire death; death.name = "Death"; death.is_life = false; death.biomass = 1200; death.stone = 20; death.population = 80;
    auto pl = params_for_seed(9001, true), pd = params_for_seed(9001, false);
    econ_run(life, pl, 2000); econ_run(death, pd, 2000);
    bool ok = life.biomass >= 0 && life.population >= 0 && death.biomass >= 0 && death.population >= 0 &&
              (life.population != death.population || life.biomass != death.biomass);
    rec("W22", "Life/Death economy presets evolve differently and stay non-negative", ok,
        "life pop=" + i64s(life.population) + " bio=" + i64s(life.biomass) + " | death pop=" + i64s(death.population) + " bio=" + i64s(death.biomass));
}
static void w23() {
    int bad = 0; std::string first_bad;
    for (u64 seed = 1; seed <= 32; ++seed) {
        for (int k = 0; k < 2; ++k) {
            Empire e; e.name = k == 0 ? "Life" : "Death"; e.is_life = k == 0;
            e.biomass = 1000 + static_cast<i64>(seed) * 7; e.stone = 40 + static_cast<i64>(seed); e.population = 60 + static_cast<i64>(seed % 11) * 3;
            i64 b0 = e.biomass, s0 = e.stone;
            auto p = params_for_seed(seed, k == 0);
            econ_run(e, p, 3650);
            std::string why = econ_check_conservation(e, b0, s0);
            if (!why.empty()) { bad++; if (first_bad.empty()) first_bad = why; }
        }
    }
    rec("W23", "conservation holds for 32 seeds x 2 empires x 3650 days", bad == 0,
        "bad=" + std::to_string(bad) + (first_bad.empty() ? "" : " first=" + first_bad));
}
static void w24() {
    Empire e; e.name = "Starving"; e.biomass = 0; e.stone = 0; e.population = 100000;
    EmpireParams p; p.consume_milli = 1; p.birth_milli = 0; p.death_milli = 0;
    econ_run(e, p, 10);
    rec("W24", "causal deficit: demand beyond stock is counted, stock stays zero",
        e.biomass == 0 && e.stone == 0 && e.deficit_days == 10 && e.deficit_units > 0 &&
        e.population < 100000 && e.population > 90000,
        "deficit_days=" + i64s(e.deficit_days) + " units=" + i64s(e.deficit_units) + " pop=" + i64s(e.population));
}
static void w25() {
    Empire a, b; a.name = b.name = "S"; a.biomass = b.biomass = 5000; a.population = b.population = 100;
    EmpireParams pa, pb; pa.consume_milli = 0; pa.birth_milli = 5; pa.death_milli = 2; pa.biomass_gain_milli = 0;
    pb = pa; pb.birth_milli = 15;
    econ_run(a, pa, 365); econ_run(b, pb, 365);
    rec("W25", "parameter sensitivity: higher birth rate gives >= population", b.population >= a.population && b.population > a.population && b.population > 0,
        "p5=" + i64s(a.population) + " p15=" + i64s(b.population));
}
static void w26() {
    i64 m = INT64_MAX;
    bool s1 = sat_add(m, 100) == INT64_MAX && sat_add(INT64_MIN, -100) == INT64_MIN;
    bool s2 = sat_mul(m, 2) == INT64_MAX && sat_mul(-m, 3) == INT64_MIN && sat_mul(12345, 6789) == 12345LL * 6789LL;
    Empire e; e.biomass = 100; e.stone = 10; e.population = 10; EmpireParams p; // all zero rates
    econ_run(e, p, 100);
    bool stable = e.biomass == 100 && e.stone == 10 && e.population == 10 && e.deficit_units == 0;
    Empire h; h.biomass = INT64_MAX / 2; h.stone = INT64_MAX / 2; h.population = 1000;
    EmpireParams ph; ph.biomass_gain_milli = INT64_MAX / 2; ph.stone_gain = INT64_MAX / 2; ph.consume_milli = 1000; ph.birth_milli = 500; ph.death_milli = 500;
    econ_day(h, ph);
    bool huge_ok = h.biomass >= 0 && h.stone >= 0 && h.population >= 0;
    rec("W26", "saturation/zero-rate guards: no overflow UB, zero rates are stable", s1 && s2 && stable && huge_ok,
        std::string("sat=") + (s1 ? "1" : "0") + (s2 ? "1" : "0") + " zero=" + (stable ? "1" : "0"));
}
static u64 longrun_digest(u64 seed) {
    Empire life; life.name = "Life"; life.is_life = true; life.biomass = 1000 + static_cast<i64>(seed) * 7;
    life.stone = 40 + static_cast<i64>(seed); life.population = 60 + static_cast<i64>(seed % 11) * 3;
    Empire death; death.name = "Death"; death.is_life = false; death.biomass = 800 + static_cast<i64>(seed) * 5;
    death.stone = 20 + static_cast<i64>(seed) * 2; death.population = 50 + static_cast<i64>(seed % 7) * 4;
    auto pl = params_for_seed(seed, true), pd = params_for_seed(seed, false);
    econ_run(life, pl, 3650); econ_run(death, pd, 3650);
    std::string s = "L:" + i64s(life.biomass) + "," + i64s(life.stone) + "," + i64s(life.population) + "," +
                    i64s(life.biomass_produced) + "," + i64s(life.biomass_consumed) + "," + i64s(life.deficit_units) +
                    "|D:" + i64s(death.biomass) + "," + i64s(death.stone) + "," + i64s(death.population) + "," +
                    i64s(death.biomass_produced) + "," + i64s(death.biomass_consumed) + "," + i64s(death.deficit_units);
    return hash64(s, seed);
}
static void w27() {
    u64 acc1 = 0, acc2 = 0;
    for (u64 seed = 1; seed <= 32; ++seed) { acc1 = mix64(acc1 ^ longrun_digest(seed)); }
    for (u64 seed = 1; seed <= 32; ++seed) { acc2 = mix64(acc2 ^ longrun_digest(seed)); }
    rec("W27", "32 seeds x 3650 days long-run aggregate digest is reproducible", acc1 == acc2 && acc1 != 0, hex64(acc1));
}
static void w28() {
    std::string root = "/tmp/w7-qtest";
    std::error_code ec; fs::remove_all(root, ec); fs::create_directories(root, ec);
    ActivationQueue q(4); int rej = 0;
    for (int i = 0; i < 20; ++i) if (!q.submit(4000 + i, "k" + std::to_string(i))) rej++;
    bool bounded = q.pending() <= 4 && q.high_water() <= 4 && rej == 16 && q.backpressure() == 16;
    WorldRegions wr(77);
    for (int i = 0; i < 4; ++i) { WorldObject o; o.id = 900 + i; o.region = 4000 + i; wr.add_object(o); std::string why; wr.deactivate(4000 + i, &why); }
    q.drain(wr, 100);
    rec("W28", "activation queue capacity is a hard bound; overflow is counted backpressure", bounded && q.pending() == 0 && q.activated() == 4,
        "high_water=" + std::to_string(q.high_water()) + " rej=" + std::to_string(rej));
}

static void write_oracle_cases() {
    const std::string dir = g_oracle_dir;
    std::error_code ec; fs::remove_all(dir, ec); fs::create_directories(dir, ec);

    // 1) generation: 64 chunks + fold
    {
        ChunkGen g(777); std::ostringstream o;
        o << "{\n \"seed\": 777,\n \"chunk_size\": " << ChunkGen::kChunkSize << ",\n \"region_chunks\": " << ChunkGen::kRegionChunks << ",\n \"chunks\": [\n";
        std::vector<Chunk> v;
        bool first = true;
        for (int y = 0; y < 8; ++y) for (int x = 0; x < 8; ++x) {
            auto c = g.gen(x, y); v.push_back(c);
            if (!first) o << ",\n";
            first = false;
            o << "  {\"x\": " << x << ", \"y\": " << y << ", \"digest\": \"" << hex64(c.digest) << "\", \"water\": " << c.water
              << ", \"ore\": " << c.ore << ", \"biomass\": " << c.biomass << "}";
        }
        o << "\n ],\n \"fold\": \"" << hex64(ChunkGen::fold(v, 777)) << "\",\n \"region_of_0_0\": " << ChunkGen::region_of(0, 0)
          << ",\n \"region_of_8_0\": " << ChunkGen::region_of(8, 0) << ",\n \"region_of_neg1_neg1\": " << ChunkGen::region_of(-1, -1) << "\n}\n";
        write_text(dir + "/gen.json", o.str());
    }
    // 2) canonical state + digest
    {
        auto s = make_state(11);
        std::vector<LedgerEvent> log;
        for (int i = 0; i < 10; ++i) {
            LedgerEvent e; e.id = 100 + static_cast<u64>(i); e.tick = 1 + i; e.cause = 0;
            e.type = (i % 2 == 0) ? "harvest" : "transfer"; e.obj = 1100 + static_cast<u64>(i % 6);
            e.region = 1000 + (i % 3); e.amount = 3;
            if (apply_event(s, e)) log.push_back(e);
        }
        write_text(dir + "/state.txt", canonical_state(s));
        write_text(dir + "/state.digest", hex64(state_digest(s)) + "\n");
    }
    // 3) migration idempotency
    {
        auto v1 = make_v1(21); auto once = migrate(v1); auto twice = migrate(once);
        std::ostringstream o;
        o << "{\n \"v1_digest\": \"" << hex64(state_digest(v1)) << "\",\n \"v2_once_digest\": \"" << hex64(state_digest(once))
          << "\",\n \"v2_twice_digest\": \"" << hex64(state_digest(twice)) << "\",\n \"once\": \""
          << hex64(hash64(canonical_state(once), 0)) << "\",\n \"twice\": \"" << hex64(hash64(canonical_state(twice), 0))
          << "\",\n \"v1_version\": " << v1.version << ",\n \"v2_version\": " << once.version
          << ",\n \"watermark_size\": " << once.replay_ticks.size() << "\n}\n";
        write_text(dir + "/migration.json", o.str());
        write_text(dir + "/migration_v2.txt", canonical_state(once));
    }
    // 4) ledger events
    {
        WorldState s = make_state(44); std::ostringstream o;
        o << "{\n \"events\": [\n";
        LedgerEvent e1; e1.id = 1; e1.tick = 1; e1.type = "harvest"; e1.obj = 4400; e1.region = 1000; e1.amount = 3;
        LedgerEvent e2; e2.id = 2; e2.tick = 2; e2.type = "harvest"; e2.obj = 4400; e2.region = 1000; e2.amount = 1000;
        apply_event(s, e1); apply_event(s, e2);
        o << "  {\"id\": 1, \"tick\": 1, \"cause\": 0, \"type\": \"harvest\", \"obj\": 4400, \"amount\": 3},\n";
        o << "  {\"id\": 2, \"tick\": 2, \"cause\": 0, \"type\": \"harvest\", \"obj\": 4400, \"amount\": 1000}\n";
        o << " ],\n \"initial_qty\": 10,\n \"final_qty\": " << s.objects[4400].qty << ",\n \"biomass\": " << s.resources["biomass"]
          << ",\n \"deficit\": " << s.resources["deficit"] << "\n}\n";
        write_text(dir + "/ledger.json", o.str());
    }
    // 5) long run 32 seeds x 3650 days
    {
        std::ostringstream o;
        o << "{\n \"seeds\": 32,\n \"days\": 3650,\n \"empires\": [\n";
        bool first = true;
        for (u64 seed = 1; seed <= 32; ++seed) {
            for (int k = 0; k < 2; ++k) {
                Empire e; e.name = k == 0 ? "Life" : "Death"; e.is_life = k == 0;
                e.biomass = (k == 0) ? (1000 + static_cast<i64>(seed) * 7) : (800 + static_cast<i64>(seed) * 5);
                e.stone = (k == 0) ? (40 + static_cast<i64>(seed)) : (20 + static_cast<i64>(seed) * 2);
                e.population = (k == 0) ? (60 + static_cast<i64>(seed % 11) * 3) : (50 + static_cast<i64>(seed % 7) * 4);
                i64 b0 = e.biomass, s0 = e.stone;
                auto p = params_for_seed(seed, k == 0);
                econ_run(e, p, 3650);
                std::string why = econ_check_conservation(e, b0, s0);
                if (!first) o << ",\n";
                first = false;
                o << "  {\"seed\": " << seed << ", \"empire\": \"" << e.name << "\", \"bio0\": " << b0 << ", \"stone0\": " << s0
                  << ", \"biomass\": " << e.biomass << ", \"stone\": " << e.stone << ", \"population\": " << e.population
                  << ", \"biomass_produced\": " << e.biomass_produced << ", \"biomass_consumed\": " << e.biomass_consumed
                  << ", \"stone_produced\": " << e.stone_produced << ", \"stone_consumed\": " << e.stone_consumed
                  << ", \"deficit_days\": " << e.deficit_days << ", \"deficit_units\": " << e.deficit_units
                  << ", \"conservation\": \"" << why << "\", \"digest\": \"" << hex64(longrun_digest(seed)) << "\"}";
            }
        }
        o << "\n ]\n}\n";
        write_text(dir + "/longrun.json", o.str());
    }
    // 6) index
    write_text(dir + "/index.json",
               "{\n \"stage\": \"07_WORLD\",\n \"cases\": [\n"
               "  {\"name\": \"gen\", \"file\": \"gen.json\"},\n"
               "  {\"name\": \"state\", \"file\": \"state.txt\"},\n"
               "  {\"name\": \"migration\", \"file\": \"migration.json\"},\n"
               "  {\"name\": \"ledger\", \"file\": \"ledger.json\"},\n"
               "  {\"name\": \"longrun\", \"file\": \"longrun.json\"}\n ]\n}\n");
}

int main(int argc, char** argv) {
    if (argc < 3) { std::fprintf(stderr, "usage: %s <out.json> <oracle-dir>\n", argv[0]); return 2; }
    const std::string out_json = argv[1];
    g_oracle_dir = argv[2];
    w01(); w02(); w03(); w04(); w05(); w06(); w07(); w08(); w09(); w10();
    w11(); w12(); w13(); w14(); w15(); w16(); w17(); w18(); w19(); w20();
    w21(); w22(); w23(); w24(); w25(); w26(); w27(); w28();
    bool oracle_ok = false;
    try { write_oracle_cases(); oracle_ok = fs::exists(g_oracle_dir + "/index.json"); } catch (...) { oracle_ok = false; }
    rec("W29", "oracle cases written for independent Python verifier", oracle_ok, g_oracle_dir + "/index.json");

    int pass = 0, fail = 0, notrun = 0;
    for (const auto& v : g_verdict) { if (v == "PASS") pass++; else if (v == "FAIL") fail++; else notrun++; }
    std::ostringstream o;
    o << "{\n \"stage\": \"07_WORLD\",\n \"suite\": \"world_tests\",\n \"level\": \"MODEL_ONLY CPU standalone\",\n \"tests\": [\n";
    for (std::size_t i = 0; i < g_id.size(); ++i) {
        o << "  {\"id\": \"" << g_id[i] << "\", \"name\": \"" << jesc(g_name[i]) << "\", \"verdict\": \"" << g_verdict[i]
          << "\", \"detail\": \"" << jesc(g_detail[i]) << "\"}" << (i + 1 < g_id.size() ? "," : "") << "\n";
    }
    o << " ],\n \"pass\": " << pass << ", \"fail\": " << fail << ", \"not_run\": " << notrun << ", \"total\": " << g_id.size()
      << ",\n \"oracle_dir\": \"" << jesc(g_oracle_dir) << "\"\n}\n";
    write_text(out_json, o.str());
    for (std::size_t i = 0; i < g_id.size(); ++i)
        std::printf("[%s] %s %s - %s\n", g_verdict[i].c_str(), g_id[i].c_str(), g_name[i].c_str(), g_detail[i].c_str());
    std::printf("TOTAL %zu: PASS %d FAIL %d NOT_RUN %d\n", g_id.size(), pass, fail, notrun);
    return fail == 0 ? 0 : 1;
}
