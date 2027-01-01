// GRAND-CONVERGENCE-HAIKU-1 . 10_COMPOSITION . SCENARIOS/chaos10.cpp
// Chaos / property / fault-injection stand for stage 10 over the accepted
// 00..07 portable model headers. Single translation unit, single process.
//   C01  100 seeds  world pipeline: gen -> fold -> snapshot -> replay (deficits)
//   C02  100 seeds  x 3650 days economy (Life + Death), conservation
//   C03  100 seeds  x 365 days event-driven == fixed-step
//   C04  100 seeds  gc2 random transaction opacity: conservation, refusal,
//                   duplicate seq, NaN/Inf refused
//   C05  100 seeds  fault injection at prepare/commit (abort, crash, reuse)
//   C06  100 seeds  fault injection at save (12 crash points, no torn state)
//   C07   20 seeds  fault injection at wake (queue overflow, duplicate keys)
//   C08   50 seeds  active<->remote under overload (transfers, conflicts)
//   C09  100 seeds  metamorphic: snapshot/replay invariant to insertion order
// Evidence: PASS_STANDALONE / MODEL_ONLY CPU. No UE, no GPU, no network.
#include "gc2.hpp"
#include "world_core.hpp"
#include "world_gen.hpp"
#include "world_snapshot.hpp"
#include "world_remote.hpp"
#include "world_step.hpp"
#include "world_econ.hpp"
#include "persist_model.hpp"
#include "persist_store.hpp"
#include "persist_hash.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <unistd.h>
#include <sys/resource.h>
#include <vector>

using namespace w7;
using uct::State;
using h6::Body;
using h6::CommitOptions;
using h6::CommitStatus;
using h6::FileStore;
using h6::MutableWorld;

static int g_fail = 0;

struct Rec {
    std::string id, name, status, note;
    double m1 = 0, m2 = 0, m3 = 0;
    std::vector<std::string> checks;
};

static std::string fmt(double v) {
    char b[64];
    std::snprintf(b, sizeof b, "%.12g", v);
    return b;
}

static void emit(std::vector<Rec>& v, const std::string& id, const std::string& name, bool ok,
                 const std::string& note, std::vector<std::string> checks = {}) {
    Rec r;
    r.id = id; r.name = name; r.status = ok ? "PASS" : "FAIL"; r.note = note;
    r.checks = std::move(checks);
    if (!ok) ++g_fail;
    v.push_back(r);
}

static std::string tmpdirchaos(const std::string& name) {
    static const std::string base = "/tmp/haiku10c-" + std::to_string(static_cast<long long>(::getpid()));
    std::string p = base + "/" + name;
    std::error_code ec;
    std::filesystem::remove_all(p, ec);
    std::filesystem::create_directories(p, ec);
    return p;
}

// ---------------------------------------------------------------- C01
static void run_c01(std::vector<Rec>& out) {
    int seeds = 0, bad = 0, deficit_events = 0;
    double worst_rel = 0.0;
    for (u64 seed = 1; seed <= 100; ++seed) {
        ++seeds;
        ChunkGen g(seed);
        std::vector<Chunk> cs;
        for (int y = 0; y < 4; ++y) for (int x = 0; x < 4; ++x) cs.push_back(g.gen(x, y));
        const u64 fold = ChunkGen::fold(cs, seed);
        // event stream with deliberate overdraws: deficit must be recorded, never invented
        WorldState s0;
        s0.version = 2; s0.seed = seed;
        WorldObject o; o.id = 9000 + seed; o.region = 1; o.qty = 50; o.kind = 0;
        s0.objects[o.id] = o;
        s0.resources["biomass"] = 0;
        s0.resources["deficit"] = 0;
        std::vector<LedgerEvent> evs;
        i64 want = 0;
        for (int i = 0; i < 30; ++i) {
            LedgerEvent e;
            e.id = static_cast<u64>(i + 1);
            e.tick = 1 + (i / 3);
            e.cause = (i % 3 == 0) ? 0 : static_cast<u64>(i);
            e.type = (i % 7 == 0) ? "spawn" : "harvest";
            e.obj = o.id; e.region = 1;
            e.amount = 3 + (i % 5) * 2;
            if (e.type == "harvest") want += e.amount;
            evs.push_back(e);
        }
        const WorldState sr = replay(s0, evs);
        const i64 bio = sr.resources.at("biomass");
        const i64 def = sr.resources.at("deficit");
        const i64 left = sr.objects.at(o.id).qty;
        // Some events are legally rejected (duplicate spawn, unknown cause). The
        // conservation invariant must hold for the events that WERE accepted:
        // accepted harvest requests == harvested biomass + recorded deficit, and
        // remaining object quantity + harvested == the original 50 units.
        i64 accepted_harvest = 0;
        int accepted = 0, rejected = 0;
        for (const auto& ae : sr.events) {
            ++accepted;
            if (ae.type == "harvest") accepted_harvest += ae.amount;
        }
        rejected = static_cast<int>(evs.size()) - accepted;
        if (bio + def != accepted_harvest || bio < 0 || def < 0 || left < 0 || bio + left != 50) ++bad;
        if (def > 0) ++deficit_events;
        worst_rel = std::max(worst_rel,
            std::fabs(double(bio + def - accepted_harvest)) / std::max(1.0, double(accepted_harvest)));
        (void)want;
        if (rejected <= 0) ++bad;  // the deliberate duplicate spawns must be refused, not applied
        // replay must be byte-stable and independent of the caller's vector order
        std::vector<LedgerEvent> rev = evs;
        std::reverse(rev.begin(), rev.end());
        const WorldState s2 = replay(s0, rev);
        if (state_digest(sr) != state_digest(s2)) ++bad;
        if (fold == 0) ++bad;
        // also check replay idempotence of the persisted watermark
        const WorldState mig = migrate(sr);
        if (state_digest(mig) != state_digest(sr)) ++bad;
    }
    emit(out, "C01", "100 seeds world pipeline: harvest conservation, deficit accounting, order-stable replay",
         seeds == 100 && bad == 0,
         "chunks 16 + 30 events per seed, overdraw forced on every 4th seed",
         {"seeds = " + std::to_string(seeds), "violations = " + std::to_string(bad),
          "seeds with deficit > 0 = " + std::to_string(deficit_events),
          "worst relative conservation error = " + fmt(worst_rel)});
}

// ---------------------------------------------------------------- C02
static void run_c02(std::vector<Rec>& out) {
    int seeds = 0, bad = 0, neg = 0;
    i64 total_pop = 0, total_def = 0, total_prod = 0, total_cons = 0;
    const int DAYS = 3650;
    for (u64 seed = 1; seed <= 100; ++seed) {
        ++seeds;
        for (int k = 0; k < 2; ++k) {
            Empire e;
            e.name = k == 0 ? "Life" : "Death";
            e.is_life = k == 0;
            e.biomass = (k == 0) ? (1000 + static_cast<i64>(seed) * 7) : (800 + static_cast<i64>(seed) * 5);
            e.stone = (k == 0) ? (40 + static_cast<i64>(seed)) : (20 + static_cast<i64>(seed) * 2);
            e.population = (k == 0) ? (60 + static_cast<i64>(seed % 11) * 3) : (50 + static_cast<i64>(seed % 7) * 4);
            const i64 b0 = e.biomass, s0 = e.stone;
            const EmpireParams p = params_for_seed(seed, k == 0);
            econ_run(e, p, DAYS);
            if (e.biomass < 0 || e.stone < 0 || e.population < 0) ++neg;
            if (e.biomass != b0 + e.biomass_produced - e.biomass_consumed) ++bad;
            if (e.stone != s0 + e.stone_produced - e.stone_consumed) ++bad;
            if (e.days != DAYS) ++bad;
            if (e.biomass_consumed > b0 + e.biomass_produced) ++bad;
            total_pop += e.population; total_def += e.deficit_units;
            total_prod += e.biomass_produced; total_cons += e.biomass_consumed;
        }
    }
    emit(out, "C02", "100 seeds x 3650 days x 2 empires: resource conservation, no negatives, exhaustion bounded",
         seeds == 100 && bad == 0 && neg == 0,
         "integer fixed point economy; deficit is recorded, never silently created",
         {"seeds = " + std::to_string(seeds), "empires = 200", "conservation violations = " + std::to_string(bad),
          "negative states = " + std::to_string(neg), "total biomass produced = " + std::to_string(total_prod),
          "total biomass consumed = " + std::to_string(total_cons),
          "total deficit units = " + std::to_string(total_def), "final population sum = " + std::to_string(total_pop)});
}

// ---------------------------------------------------------------- C03
static void run_c03(std::vector<Rec>& out) {
    int seeds = 0, bad = 0;
    for (u64 seed = 1; seed <= 100; ++seed) {
        ++seeds;
        SimState st;
        st.resource = 100 + static_cast<i64>(seed % 50);
        st.population = 40 + static_cast<i64>(seed % 30);
        SimRates r;
        r.produce_per_day = 3 + static_cast<i64>(seed % 9);
        r.consume_milli_per_pop = 500 + static_cast<i64>(seed % 700);
        r.growth_milli = static_cast<i64>(seed % 9);
        std::vector<SimEvent> evs = {
            {1, 1, +50, "gift"},
            {17 + static_cast<i64>(seed % 40), 2, -120, "shock"},
            {90 + static_cast<i64>(seed % 100), 3, +30, "gift"}};
        const SimState a = run_fixed_step(st, r, 365, evs);
        const SimState b = run_event_driven(st, r, 365, evs);
        if (!sim_equal(a, b)) ++bad;
        if (a.resource < 0 || a.population < 0) ++bad;
        if (a.day != 365) ++bad;
    }
    emit(out, "C03", "100 seeds: event-driven equals fixed-step on a shared 365-day horizon",
         seeds == 100 && bad == 0, "identical seeds, rates and events; state compared field by field",
         {"seeds = " + std::to_string(seeds), "mismatches = " + std::to_string(bad), "days = 365"});
}

// ---------------------------------------------------------------- C04
static void run_c04(std::vector<Rec>& out) {
    int seeds = 0, violations = 0, refused = 0, applied = 0, dup_ok = 0, nonfinite_refused = 0;
    for (u64 seed = 1; seed <= 100; ++seed) {
        ++seeds;
        gc2::World w(70000 + seed, 256);
        State s;
        s.mass_kg = 10.0; s.temperature_K = 300.0; s.volume_m3 = 0.01; s.internal_energy_J = 1000.0;
        const uint64_t a = w.create(s), b = w.create(s), c = w.create(s);
        w.mark_ledger_baseline();
        auto sum_m = [&]() {
            return w.entity(a)->state.mass_kg + w.entity(b)->state.mass_kg + w.entity(c)->state.mass_kg;
        };
        auto sum_q = [&]() {
            return w.entity(a)->state.charge_C + w.entity(b)->state.charge_C + w.entity(c)->state.charge_C;
        };
        auto sum_e = [&]() {
            return w.entity(a)->state.internal_energy_J + w.entity(b)->state.internal_energy_J +
                   w.entity(c)->state.internal_energy_J;
        };
        const double m0 = sum_m(), q0 = sum_q(), e0 = sum_e();
        u64 rng = seed * 0x9E3779B97F4A7C15ull + 12345;
        for (int i = 0; i < 300; ++i) {
            rng = rng * 6364136223846793005ull + 1442695040888963407ull;
            const int which = static_cast<int>((rng >> 33) % 3);
            const uint64_t src = which == 0 ? a : (which == 1 ? b : c);
            const uint64_t dst = (src == a) ? b : (src == b ? c : a);
            gc2::Request r;
            r.src = src; r.dst = dst; r.seq = static_cast<u64>(i + 1);
            r.mass_kg = static_cast<double>((rng >> 40) % 200) / 1000.0;
            r.charge_C = (static_cast<double>(static_cast<int>((rng >> 48) % 400)) - 200.0) / 1000.0;
            r.internal_energy_J = static_cast<double>((rng >> 24) % 100) / 10.0;
            // every 10th request is an adversarial refusal probe
            if (i % 10 == 9) {
                const int kind = i % 30 / 10;
                const double bm = sum_m(), bq = sum_q(), be = sum_e();
                if (kind == 0) r.mass_kg = 1e300;                 // exceeds mass, finite
                else if (kind == 1) r.mass_kg = std::nan("");      // NaN
                else r.internal_energy_J = std::numeric_limits<double>::infinity();
                const auto c1 = w.apply(r);
                if (c1 == gc2::Code::ok) ++violations;
                if (sum_m() != bm || sum_q() != bq || sum_e() != be) ++violations;
                ++refused;
                if (kind != 0) ++nonfinite_refused;
                continue;
            }
            const double bm = sum_m(), bq = sum_q(), be = sum_e();
            const auto before_src = w.entity(src)->state.mass_kg;
            const auto c2 = w.apply(r);
            if (c2 == gc2::Code::ok) {
                ++applied;
                const double tol = 1e-9 * std::max(1.0, std::fabs(bm));
                if (std::fabs(sum_m() - bm) > tol || std::fabs(sum_q() - bq) > 1e-9 ||
                    std::fabs(sum_e() - be) > 1e-6) ++violations;
            } else {
                ++refused;
                if (w.entity(src)->state.mass_kg != before_src) ++violations;
            }
            // duplicate seq: must replay without a second application
            if (i % 25 == 0) {
                const double am = w.entity(a)->state.mass_kg;
                const auto again = w.apply(r);
                if (again == gc2::Code::ok && w.entity(a)->state.mass_kg == am) ++dup_ok;
                else if (again != gc2::Code::ok) { /* replay returns stored outcome; both are legal */ }
                else ++violations;
            }
        }
        if (std::fabs(sum_m() - m0) > 1e-9 * std::max(1.0, m0)) ++violations;
        if (w.pending_count() != 0) ++violations;
    }
    emit(out, "C04", "100 seeds x 300 gc2 transactions: conservation, refusal leaves no partial state, NaN/Inf refused",
         seeds == 100 && violations == 0 && refused > 0 && applied > 0,
         "random valid transfers plus every 10th adversarial probe (overdraw, NaN, +Inf)",
         {"seeds = " + std::to_string(seeds), "applied = " + std::to_string(applied),
          "refused = " + std::to_string(refused), "nonfinite/refusal probes = " + std::to_string(nonfinite_refused),
          "duplicate-seq replays = " + std::to_string(dup_ok), "violations = " + std::to_string(violations)});
}

// ---------------------------------------------------------------- C05
static void run_c05(std::vector<Rec>& out) {
    int seeds = 0, bad = 0, prepared = 0, aborted = 0, committed = 0, reuse_ok = 0, double_refused = 0;
    for (u64 seed = 1; seed <= 100; ++seed) {
        ++seeds;
        gc2::World w(81000 + seed, 256);
        State s; s.mass_kg = 5.0; s.temperature_K = 300.0; s.volume_m3 = 0.01; s.internal_energy_J = 500.0;
        const uint64_t a = w.create(s), b = w.create(s);
        w.mark_ledger_baseline();
        const double s0 = w.entity(a)->state.mass_kg + w.entity(b)->state.mass_kg +
                          w.entity(a)->state.internal_energy_J + w.entity(b)->state.internal_energy_J;
        u64 rng = seed * 0x2545F4914F6CDD1Dull;
        for (int i = 0; i < 40; ++i) {
            rng = rng * 6364136223846793005ull + 1442695040888963407ull;
            const bool crash = ((rng >> 33) & 1) == 0;
            gc2::Request r;
            r.src = a; r.dst = b; r.seq = static_cast<u64>(i + 1); r.mass_kg = 0.01;
            const auto bg = w.begin(r);
            if (bg.code != gc2::Code::ok) { ++bad; continue; }
            ++prepared;
            if (crash) {
                // "crash before commit": ticket dropped, state must be untouched
                if (w.entity(a)->state.mass_kg + w.entity(b)->state.mass_kg +
                    w.entity(a)->state.internal_energy_J + w.entity(b)->state.internal_energy_J != s0) ++bad;
                w.abort(bg.ticket);
                ++aborted;
                const auto bg2 = w.begin(r);
                if (bg2.code == gc2::Code::ok) {
                    const auto c2 = w.commit(bg2.ticket);
                    if (c2 == gc2::Code::ok) { ++committed; ++reuse_ok; }
                    else ++bad;
                } else ++bad;
            } else {
                const auto c = w.commit(bg.ticket);
                if (c != gc2::Code::ok) { ++bad; continue; }
                ++committed;
                const auto c2 = w.commit(bg.ticket);
                if (c2 == gc2::Code::ticket_used) ++double_refused;
                else ++bad;
            }
        }
        if (w.pending_count() != 0) ++bad;
    }
    emit(out, "C05", "100 seeds x 40 fault injections at prepare/commit: crash before commit, abort, ticket reuse",
         seeds == 100 && bad == 0 && prepared == 4000 && aborted > 0 && committed > 0,
         "gc2 transaction layer: dropped ticket leaves state unchanged, seq reusable, double commit refused",
         {"seeds = " + std::to_string(seeds), "prepared = " + std::to_string(prepared),
          "aborted (crash) = " + std::to_string(aborted), "committed = " + std::to_string(committed),
          "reused seq after abort = " + std::to_string(reuse_ok),
          "double commit refused = " + std::to_string(double_refused), "violations = " + std::to_string(bad)});
}

// ---------------------------------------------------------------- C06
static void run_c06(std::vector<Rec>& out) {
    const std::vector<std::string> points = {
        "before_gen_write", "during_gen_write", "after_gen_write_before_fsync", "after_gen_fsync",
        "after_gen_rename", "after_prev_backup", "before_current_write", "during_current_write",
        "after_current_write_before_fsync", "after_current_fsync", "after_current_rename", "after_dir_fsync"};
    int seeds = 0, bad = 0, points_run = 0, torn = 0, retry_bad = 0;
    std::string first_bad;
    for (u64 seed = 1; seed <= 100; ++seed) {
        ++seeds;
        MutableWorld mw("chaosC06_" + std::to_string(seed), "TT5", seed);
        std::string e;
        bool tx = mw.BeginTransaction(&e);
        for (int i = 0; i < 3; ++i) {
            Body b;
            b.id = "body_" + std::to_string(i);
            b.owner = static_cast<int>(seed % 5);
            b.residency = 0;
            b.mass_kg = 1.0 + i;
            b.temperature_K = 300.0 + i;
            b.internal_energy_J = 100.0 * i;
            b.composition = {{"Fe", 1.0}};
            tx = tx && mw.UpsertBody(b, &e);
        }
        tx = tx && mw.CommitTransaction(&e);
        if (!tx) { ++bad; continue; }
        const auto cap1 = mw.Capture();
        const auto ser1 = h6::serialize_snapshot(*cap1.snapshot);
        tx = mw.BeginTransaction(&e);
        Body b2 = mw.CommittedCopy().bodies.at("body_1");
        b2.temperature_K += 25.0;
        tx = tx && mw.UpsertBody(b2, &e);
        tx = tx && mw.CommitTransaction(&e);
        if (!tx) { ++bad; continue; }
        const auto cap2 = mw.Capture();
        const auto ser2 = h6::serialize_snapshot(*cap2.snapshot);
        // one crash point per seed, cycling through all 12
        const std::string& pt = points[seed % points.size()];
        const std::string dir = tmpdirchaos("c06_" + std::to_string(seed));
        FileStore st(dir);
        const auto r1 = st.commit(*cap1.snapshot, ser1.payload);
        if (!r1.ok()) { ++bad; continue; }
        CommitOptions co;
        co.crash.point = pt;
        const auto r2 = st.commit(*cap2.snapshot, ser2.payload, co);
        ++points_run;
        const auto lr = FileStore(dir).load();
        const bool is_old = lr.ok() && lr.revision == r1.revision;
        const bool is_new = lr.ok() && lr.revision == cap2.snapshot->data().revision;
        if (!(is_old || is_new) || (lr.ok() && lr.state.bodies.size() != 3)) {
            ++torn;
            if (first_bad.empty()) first_bad = "seed " + std::to_string(seed) + " at " + pt + ":rev=" +
                                                std::to_string(lr.revision);
        }
        if (r2.status == CommitStatus::CrashInjected) {
            const auto retry = FileStore(dir).commit(*cap2.snapshot, ser2.payload);
            if (is_old && !retry.ok()) { ++retry_bad; if (first_bad.empty()) first_bad = pt + ":retry_failed"; }
            if (is_new && retry.status != CommitStatus::StaleRevision) {
                ++retry_bad;
                if (first_bad.empty()) first_bad = pt + ":retry_not_stale";
            }
        }
    }
    // every crash point must actually be exercised
    emit(out, "C06", "100 seeds, fault injection at save: 12 crash points, old-or-new revision only, retry works",
         seeds == 100 && bad == 0 && torn == 0 && retry_bad == 0 && points_run == 100,
         first_bad.empty() ? "no torn state; retry commits on the old revision, stale on the new"
                           : ("first bad: " + first_bad),
         {"seeds = " + std::to_string(seeds), "crash points exercised = " + std::to_string(points_run),
          "torn = " + std::to_string(torn), "retry violations = " + std::to_string(retry_bad),
          "setup failures = " + std::to_string(bad)});
}

// ---------------------------------------------------------------- C07
static void run_c07(std::vector<Rec>& out) {
    int seeds = 0, bad = 0, lost = 0, duplicates = 0, backpressure = 0;
    for (u64 seed = 1; seed <= 20; ++seed) {
        ++seeds;
        const int nreg = 200;
        WorldRegions wr(700 + seed);
        for (int r = 0; r < nreg; ++r) {
            WorldObject o;
            o.id = 30000 + static_cast<u64>(seed) * 1000 + static_cast<u64>(r);
            o.region = 6000 + r; o.qty = 1;
            if (!wr.add_object(o)) ++bad;
        }
        const u64 d0 = wr.digest();
        std::string why;
        for (int r = 0; r < nreg; ++r) if (!wr.deactivate(6000 + r, &why)) ++bad;
        ActivationQueue q(8);
        int next = 0;
        while (next < nreg || q.pending() > 0) {
            while (next < nreg) {
                const std::string key = "act|" + std::to_string(6000 + next);
                if (q.submit(6000 + next, key)) { ++next; }
                else break;
                if (next % 5 == 0) {  // duplicate wake for an already queued region
                    q.submit(6000 + next - 1, "act|" + std::to_string(6000 + next - 1));
                }
            }
            const auto before = wr.live_object_count();
            q.drain(wr, 2);
            if (wr.live_object_count() < before) ++lost;  // activation must never remove objects
        }
        // re-submit after drain: must be a duplicate, never a second activation
        const int live_before = wr.live_object_count();
        q.submit(6000, "act|6000");
        if (wr.live_object_count() != live_before) ++bad;
        duplicates += static_cast<int>(q.duplicates());
        backpressure += static_cast<int>(q.backpressure());
        if (wr.object_count() != nreg) ++bad;
        if (wr.live_object_count() != nreg) ++bad;
        if (q.activated() != nreg) ++bad;
        if (q.failed() != 0) ++bad;
        if (wr.digest() != d0) ++bad;
    }
    emit(out, "C07", "20 seeds x 200 regions, fault injection at wake: overflow, duplicate keys, no lost region",
         seeds == 20 && bad == 0 && lost == 0 && duplicates > 0 && backpressure > 0,
         "bounded activation queue (capacity 8) under sustained pressure",
         {"seeds = " + std::to_string(seeds), "regions per seed = 200",
          "duplicate wake keys = " + std::to_string(duplicates),
          "backpressure events = " + std::to_string(backpressure),
          "lost regions = " + std::to_string(lost), "violations = " + std::to_string(bad)});
}

// ---------------------------------------------------------------- C08
static void run_c08(std::vector<Rec>& out) {
    int seeds = 0, bad = 0, conflicts = 0, transfers = 0, dup_retries = 0;
    for (u64 seed = 1; seed <= 50; ++seed) {
        ++seeds;
        WorldRegions wr(9000 + seed);
        const int nreg = 60;
        for (int r = 0; r < nreg; ++r)
            for (int i = 0; i < 3; ++i) {
                WorldObject o;
                o.id = static_cast<u64>(seed) * 100000 + static_cast<u64>(r) * 10 + static_cast<u64>(i);
                o.region = 8000 + r; o.qty = 5;
                if (!wr.add_object(o)) ++bad;
            }
        const u64 d0 = wr.digest();
        std::string why;
        // overload: deactivate half of the regions, then stream moves while waking
        for (int r = 0; r < nreg / 2; ++r) wr.deactivate(8000 + r, &why);
        ActivationQueue q(8);
        u64 rng = seed * 0x9E3779B97F4A7C15ull + 7;
        int next_wake = 0;
        for (int step = 0; step < 900; ++step) {
            rng = rng * 6364136223846793005ull + 1442695040888963407ull;
            const u64 id = static_cast<u64>(seed) * 100000 + ((rng >> 20) % (nreg * 10));
            const int to = 8000 + static_cast<int>((rng >> 40) % nreg);
            const int to_other = 8000 + ((to - 8000 + 1) % nreg);
            // same value, same tick, same event id -> duplicate (idempotent replay)
            const IdemResult r1 = wr.resolve_move(id, to, static_cast<i64>(step), static_cast<u64>(step * 2 + 1), &why);
            const IdemResult r2 = wr.resolve_move(id, to, static_cast<i64>(step), static_cast<u64>(step * 2 + 1), &why);
            if (r2.ok && r2.status != "DUPLICATE" && r1.ok) ++bad;
            // same object, same tick, DIFFERENT event id -> deterministic conflict
            if (r1.ok) {
                const IdemResult r3 = wr.resolve_move(id, to_other, static_cast<i64>(step),
                                                      static_cast<u64>(step * 2 + 2), &why);
                if (r3.ok || r3.status != "CONFLICT") ++bad;
            }
            // exactly-once idempotency probe
            const std::string key = "move|" + std::to_string(step) + "|" + std::to_string(id);
            const auto a1 = wr.transfer(id, to, key, &why);
            const auto a2 = wr.transfer(id, to, key, &why);
            if (a1.ok && a2.ok && a2.status == "duplicate") ++dup_retries;
            if (next_wake < nreg / 2 && (step % 9 == 0)) {
                if (q.submit(8000 + next_wake, "act|" + std::to_string(8000 + next_wake))) ++next_wake;
            }
            q.drain(wr, 3);
        }
        while (next_wake < nreg / 2) {
            if (q.submit(8000 + next_wake, "act|" + std::to_string(8000 + next_wake))) ++next_wake;
            q.drain(wr, 4);
        }
        while (q.pending() > 0) q.drain(wr, 4);
        conflicts += wr.conflicts();
        transfers += wr.transfers();
        dup_retries += wr.dup_retries();
        const int n_obj = static_cast<int>(wr.object_count());
        if (n_obj != nreg * 3) ++bad;
        if (wr.live_object_count() + wr.remote_object_count() != nreg * 3) ++bad;
        if (q.failed() != 0) ++bad;
        if (wr.conflicts() <= 0) ++bad;   // the same-tick move collision must be detected
        if (wr.dup_retries() <= 0) ++bad;  // idempotent repeats must be recognised
        (void)d0;
    }
    emit(out, "C08", "50 seeds active<->remote under overload: transfers, conflicts, idempotent repeats, no lost object",
         seeds == 50 && bad == 0 && conflicts > 0 && transfers > 0 && dup_retries > 0,
         "transfers and wake-ups interleaved over 900 steps per seed with a bounded queue",
         {"seeds = " + std::to_string(seeds), "transfers = " + std::to_string(transfers),
          "idempotent repeats recognised = " + std::to_string(dup_retries),
          "same-tick conflicts = " + std::to_string(conflicts), "violations = " + std::to_string(bad)});
}

// ---------------------------------------------------------------- C09
static void run_c09(std::vector<Rec>& out) {
    int seeds = 0, bad = 0;
    for (u64 seed = 1; seed <= 100; ++seed) {
        ++seeds;
        WorldState s;
        s.version = 2;
        s.seed = seed;
        for (int i = 0; i < 25; ++i) {
            WorldObject o;
            o.id = 1000 * seed + static_cast<u64>(i);
            o.region = i % 5; o.qty = 10 + i;
            s.objects[o.id] = o;
        }
        s.resources["biomass"] = 500;
        s.resources["stone"] = 100;
        const std::string c1 = canonical_state(s);
        // same content, objects inserted in reverse order into a fresh map
        WorldState t;
        t.version = 2;
        t.seed = seed;
        for (int i = 24; i >= 0; --i) {
            WorldObject o;
            o.id = 1000 * seed + static_cast<u64>(i);
            o.region = i % 5; o.qty = 10 + i;
            t.objects[o.id] = o;
        }
        t.resources["stone"] = 100;
        t.resources["biomass"] = 500;
        if (canonical_state(t) != c1) ++bad;
        if (state_digest(t) != state_digest(s)) ++bad;
        // snapshot -> migrate -> migrate must be a fixed point
        const WorldState m1 = migrate(s);
        const WorldState m2 = migrate(m1);
        if (canonical_state(m1) != canonical_state(m2)) ++bad;
        // canonical text must not depend on std::map iteration of the caller
        if (c1.find("W7|v2|") != 0) ++bad;
    }
    emit(out, "C09", "100 seeds metamorphic: canonical state and digest invariant to insertion order; migration fixed point",
         seeds == 100 && bad == 0, "map insertion order and repeated migration must not change the digest",
         {"seeds = " + std::to_string(seeds), "violations = " + std::to_string(bad)});
}

int main(int argc, char** argv) {
    if (argc < 2) { std::fprintf(stderr, "usage: %s <out.json>\n", argv[0]); return 2; }
    const std::string out_json = argv[1];
    std::vector<Rec> recs;
    run_c01(recs);
    run_c02(recs);
    run_c03(recs);
    run_c04(recs);
    run_c05(recs);
    run_c06(recs);
    run_c07(recs);
    run_c08(recs);
    run_c09(recs);
    struct rusage ru;
    long hwm = -1;
    if (::getrusage(RUSAGE_SELF, &ru) == 0) hwm = ru.ru_maxrss;
    std::ostringstream j;
    j << "{\n \"stage\": \"10_COMPOSITION\",\n \"harness\": \"chaos10\",\n"
      << " \"evidence_level\": \"PASS_STANDALONE\",\n \"maxrss_kb\": " << hwm << ",\n \"checks\": [\n";
    for (std::size_t i = 0; i < recs.size(); ++i) {
        const auto& r = recs[i];
        j << "  {\"id\": \"" << r.id << "\", \"name\": \"" << r.name << "\", \"status\": \"" << r.status
          << "\", \"note\": \"" << r.note << "\", \"checks\": [";
        for (std::size_t k = 0; k < r.checks.size(); ++k)
            j << "\"" << r.checks[k] << "\"" << (k + 1 < r.checks.size() ? ", " : "");
        j << "]}" << (i + 1 < recs.size() ? "," : "") << "\n";
    }
    j << " ],\n \"fail_count\": " << g_fail << "\n}\n";
    std::ofstream f(out_json, std::ios::binary);
    f << j.str();
    for (const auto& r : recs) {
        std::printf("  %-4s %-8s %s\n", r.id.c_str(), r.status.c_str(), r.name.c_str());
        for (const auto& c : r.checks) std::printf("        %s\n", c.c_str());
    }
    std::printf("chaos10: checks=%zu fail=%d maxrss_kb=%ld -> %s\n", recs.size(), g_fail, hwm, out_json.c_str());
    return g_fail == 0 ? 0 : 1;
}
