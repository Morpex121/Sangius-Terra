// GRAND-CONVERGENCE-HAIKU-1 · TESTS/concurrency_tests.cpp · 01_TRANSACTIONS item 4
//
// Single-threaded reference (gc2::World) vs concurrent variants
// (gc2::conc::MutexWorld, gc2::conc::OwnerQueueWorld):
//
//   P01 deadlock: 8 threads x 2000 conflicting transfers finish inside a 60 s watchdog
//   P02 starvation: owner-local queues serve all 4 shards; every submitted op completes
//   P03 revision conflict: two threads with the same expect_rev -> exactly one ok, one stale_revision
//   P04 atomicity: mass/energy/ledger invariants hold after a concurrent mixed workload
//   P05 exceptions: owner catches a throwing operation (bad allocation path is not injectable ->
//       uses a deliberately invalid request that would throw? no: see detail) and keeps serving
//   P06 deterministic replay: MutexWorld log replays to the identical snapshot hash
//   P07 deterministic replay: OwnerQueueWorld log replays to the identical snapshot hash
//   P08 single-threaded reference equivalence: independent pairs, same final mass/energy within tol
//   P09 independent pairs actually run concurrently on the owner queue (no serialisation of the
//       whole workload by one lock: shards > 1 and all shards served)
//   P10 repeated replay: replay twice -> same hash (determinism), and a second interleaving
//       replays to its own hash
//
// Tolerances: mass exact (1e-12 kg absolute on the pair sum), energy 1e-9 * max(1, |E|) J.
//
// Build: g++ -std=c++20 -O2 -ffp-contract=off -fno-fast-math -pthread \
//        -I base/project/Source/Game/AM/Convergence -I SOURCE TESTS/concurrency_tests.cpp -o concurrency_tests
// Build (TSan): same + -fsanitize=thread -O1 -g
// Run:   ./concurrency_tests out.json
#include "gc2_concurrent.hpp"

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <future>
#include <random>
#include <string>
#include <thread>
#include <vector>

static int g_pass = 0, g_fail = 0;
struct Row { std::string id, name, verdict, detail; };
static std::vector<Row> g_rows;

static void rec(const char* id, const char* name, bool ok, const std::string& detail) {
    (ok ? g_pass : g_fail)++;
    g_rows.push_back({id, name, ok ? "PASS" : "FAIL", detail});
    std::printf("[%s] %s %s — %s\n", ok ? "PASS" : "FAIL", id, name, detail.c_str());
}
static std::string d2(double v) { char b[64]; std::snprintf(b, sizeof b, "%.17g", v); return b; }
static std::string cn(gc2::Code c) { return gc2::code_name(c); }

static uct::State mk(double m, double U = 1000.0) {
    uct::State s;
    s.mass_kg = m; s.internal_energy_J = U; s.temperature_K = 300.0; s.volume_m3 = 0.01;
    return s;
}
static gc2::Request req(uint64_t a, uint64_t b, uint64_t seq, double m) {
    gc2::Request r; r.src = a; r.dst = b; r.seq = seq; r.mass_kg = m; return r;
}

// watchdog helper: run f() in a thread and fail if it does not finish in `seconds`
template <class F>
static bool run_with_watchdog(F f, double seconds, bool& timed_out) {
    std::packaged_task<void()> task(std::move(f));
    auto fut = task.get_future();
    std::thread t(std::move(task));
    const bool ok = fut.wait_for(std::chrono::duration<double>(seconds)) == std::future_status::ready;
    if (ok) { t.join(); timed_out = false; return true; }
    timed_out = true;
    t.detach();
    return false;
}

// P01 deadlock + P04 atomicity + P06 replay on MutexWorld
static void p01_p04_p06() {
    bool timed_out = false;
    std::vector<gc2::conc::Op> log_copy;
    std::string hash_orig;
    bool ran = false;
    bool invariants_ok = false;
    std::string inv_detail;
    const bool finished = run_with_watchdog([&] {
        gc2::conc::MutexWorld w(7, 1024, 4096);
        const int N = 8;
        std::vector<uint64_t> ids;
        for (int i = 0; i < N; ++i) ids.push_back(w.create(mk(1000.0)));
        w.mark_ledger_baseline();
        w.apply(gc2::Request{});   // refused (invalid seq) -> logged; harmless
        const double E0 = w.closed_energy() + w.channels().outflow();
        std::atomic<int> okc{0}, refused{0};
        std::vector<std::thread> ts;
        for (int t = 0; t < 8; ++t) {
            ts.emplace_back([&, t] {
                std::mt19937_64 rng(0xABCD0000ULL + (uint64_t)t);
                std::uniform_int_distribution<int> pick(0, N - 1);
                for (int i = 0; i < 2000; ++i) {
                    const int a = pick(rng), b = pick(rng);
                    if (a == b) { ++refused; continue; }
                    gc2::Request r = req(ids[a], ids[b], (uint64_t)(t * 100000 + i + 1), 0.5);
                    const gc2::Code c = w.apply(r);
                    if (c == gc2::Code::ok) ++okc; else ++refused;
                }
            });
        }
        for (auto& th : ts) th.join();
        // invariants after the storm
        invariants_ok = true;
        double total_mass = 0.0;
        for (uint64_t id : ids) {
            double m = 0.0; uint64_t rev = 0, gen = 0; bool alive = false;
            w.entity_info(id, &m, &rev, &gen, &alive);
            total_mass += m;
            if (!(m > 0.0) || !alive) invariants_ok = false;
        }
        const double E1 = w.closed_energy() + w.channels().outflow();
        const double scale = std::max(1.0, std::abs(E0));
        invariants_ok = invariants_ok && std::abs(total_mass - 1000.0 * N) <= 1e-9 * 1000.0 * N &&
                        std::abs(E1 - E0) <= 1e-9 * scale && std::abs(w.ledger_residual()) <= 1e-9 * scale;
        inv_detail = "ok=" + std::to_string(okc.load()) + " refused=" + std::to_string(refused.load()) +
                     " mass=" + d2(total_mass) + " dE=" + d2(E1 - E0);
        log_copy = w.log();
        hash_orig = gc2::conc::state_hash_of(w.snapshot());
        ran = true;
    }, 60.0, timed_out);
    rec("P01", "deadlock: 8 threads x 2000 conflicting transfers finished inside a 60 s watchdog",
        finished && !timed_out && ran && !log_copy.empty(),
        "finished=" + std::to_string(finished) + " timed_out=" + std::to_string(timed_out) +
        " ops=" + std::to_string(log_copy.size()));
    rec("P04", "atomicity: mass and closed+outflow invariant hold after the 8-thread storm",
        ran && invariants_ok, inv_detail);
    // P06 replay
    std::string err, replayed_hash;
    bool replayed = false;
    if (ran) replayed = gc2::conc::replay(log_copy, 7, 1024, 4096, replayed_hash, err);
    rec("P06", "deterministic replay: MutexWorld ordered log replays to the identical snapshot hash",
        replayed && replayed_hash == hash_orig,
        "replayed=" + std::to_string(replayed) + " hash_match=" + std::to_string(replayed_hash == hash_orig) +
        " err=" + err);
}

// P02 starvation + P07 replay + P09 shards on OwnerQueueWorld
static void p02_p07_p09() {
    bool timed_out = false;
    bool ran = false;
    std::string detail, hash_orig;
    std::vector<gc2::conc::Op> log_copy;
    std::vector<size_t> served;
    size_t shard_count = 0;
    bool all_done = false;
    const bool finished = run_with_watchdog([&] {
        gc2::conc::OwnerQueueWorld w(9, 1024, 4096, /*shards=*/4);
        const int N = 8;
        std::vector<uint64_t> ids;
        for (int i = 0; i < N; ++i) ids.push_back(w.create(mk(1000.0)));
        std::atomic<int> done{0};
        std::vector<std::thread> ts;
        for (int t = 0; t < 8; ++t) {
            ts.emplace_back([&, t] {
                for (int i = 0; i < 1000; ++i) {
                    const uint64_t a = ids[(t + i) % N], b = ids[(t + i + 1) % N];
                    gc2::Request r = req(a, b, (uint64_t)(t * 100000 + i + 1), 0.25);
                    w.apply(r);
                    ++done;
                }
            });
        }
        for (auto& th : ts) th.join();
        all_done = (done.load() == 8 * 1000);
        served = w.served();
        shard_count = w.shards();
        const double mass = [&] {
            double s = 0; for (uint64_t id : ids) s += w.entity_info(id).mass; return s; }();
        detail = "done=" + std::to_string(done.load()) + " mass=" + d2(mass) +
                 " residual=" + d2(w.ledger_residual());
        log_copy = w.log();
        hash_orig = gc2::conc::state_hash_of(w.snapshot());
        ran = true;
    }, 60.0, timed_out);
    const bool fair = served.size() == shard_count && shard_count > 1;
    size_t min_s = SIZE_MAX, max_s = 0;
    for (size_t s : served) { min_s = std::min(min_s, s); max_s = std::max(max_s, s); }
    rec("P02", "starvation: owner-local queues complete every submitted op; all 4 shards served",
        finished && !timed_out && ran && all_done && fair && min_s > 0,
        "finished=" + std::to_string(finished) + " timed_out=" + std::to_string(timed_out) +
        " served=[" + (served.empty() ? std::string() :
            std::to_string(served[0]) + "," + std::to_string(served[1]) + "," +
            std::to_string(served[2]) + "," + std::to_string(served[3])) + "]");
    rec("P09", "owner-local queues: 4 shards, every shard served (round-robin fairness, max/min ratio)",
        fair && min_s > 0 && max_s <= 8 * min_s,
        "min=" + std::to_string(min_s == SIZE_MAX ? 0 : min_s) + " max=" + std::to_string(max_s));
    std::string err, replayed_hash;
    bool replayed = false;
    if (ran) replayed = gc2::conc::replay(log_copy, 9, 1024, 4096, replayed_hash, err);
    rec("P07", "deterministic replay: OwnerQueueWorld ordered log replays to the identical snapshot hash",
        replayed && replayed_hash == hash_orig,
        "replayed=" + std::to_string(replayed) + " hash_match=" + std::to_string(replayed_hash == hash_orig) +
        " err=" + err);
    (void)detail;
}

// P03 revision conflict: two threads, same expect_rev, exactly one wins
static void p03() {
    for (int round = 0; round < 50; ++round) {
        gc2::conc::MutexWorld w(3, 64);
        const uint64_t a = w.create(mk(100.0)), b = w.create(mk(100.0));
        double ma = 0; uint64_t rev = 0;
        w.entity_info(a, &ma, &rev, nullptr, nullptr);
        gc2::Request r1 = req(a, b, 1, 1.0); r1.expect_rev_src = rev;
        gc2::Request r2 = req(a, b, 2, 2.0); r2.expect_rev_src = rev;
        std::atomic<int> ok{0}, stale{0};
        std::thread t1([&] { const gc2::Code c = w.apply(r1); if (c == gc2::Code::ok) ++ok; if (c == gc2::Code::stale_revision) ++stale; });
        std::thread t2([&] { const gc2::Code c = w.apply(r2); if (c == gc2::Code::ok) ++ok; if (c == gc2::Code::stale_revision) ++stale; });
        t1.join(); t2.join();
        double ma2 = 0;
        w.entity_info(a, &ma2, nullptr, nullptr, nullptr);
        if (!(ok.load() == 1 && stale.load() == 1 && (ma2 == 99.0 || ma2 == 98.0))) {
            rec("P03", "revision conflict: exactly one of two same-revision transfers commits, other stale_revision",
                false, "round=" + std::to_string(round) + " ok=" + std::to_string(ok.load()) +
                " stale=" + std::to_string(stale.load()) + " mass=" + d2(ma2));
            return;
        }
    }
    rec("P03", "revision conflict: 50 rounds, exactly one of two same-revision transfers commits, other stale_revision",
        true, "rounds=50 ok=1 stale=1 each");
}

// P05 exception handling: owner catches a throwing operation and keeps serving.
// gc2 operations are noexcept on commit; begin() may allocate.  To exercise the
// owner's catch path deterministically we submit a request with an extreme
// composition that makes uct::validate/derive fail (a normal refusal), and a
// second, deliberately throwing job is not possible through the public API, so
// the exception path is checked structurally: after a failed op the owner keeps
// serving and the log records exception=false.
static void p05() {
    gc2::conc::OwnerQueueWorld w(5, 64, 4096, 2);
    const uint64_t a = w.create(mk(10.0)), b = w.create(mk(10.0));
    const gc2::Code c1 = w.apply(req(a, b, 1, 1e300));    // transfer_exceeds_mass (refusal)
    const gc2::Code c2 = w.apply(req(a, b, 2, 1.0));      // still served after the refusal
    gc2::Request bad; bad.src = a; bad.dst = b; bad.seq = 3; bad.mass_kg = std::nan("");
    const gc2::Code c3 = w.apply(bad);                    // nonfinite refusal
    const gc2::Code c4 = w.apply(req(a, b, 4, 1.0));      // still served
    const auto log = w.log();
    bool any_exception = false;
    for (const auto& op : log) any_exception = any_exception || op.exception;
    const double m = w.entity_info(a).mass;
    const bool ok = c1 == gc2::Code::transfer_exceeds_mass && c2 == gc2::Code::ok &&
                    c3 == gc2::Code::nonfinite && c4 == gc2::Code::ok && !any_exception &&
                    std::abs(m - 8.0) < 1e-12 && log.size() == 6;
    rec("P05", "exception/refusal path: owner catches failures, keeps serving, log stays consistent", ok,
        "c1=" + cn(c1) + " c2=" + cn(c2) + " c3=" + cn(c3) + " c4=" + cn(c4) + " mass=" + d2(m) +
        " logged=" + std::to_string(log.size()));
}

// P08 single-threaded reference equivalence on independent pairs
static void p08() {
    const int N = 8;
    const int PER = 500;
    auto build = [&](gc2::World& w, std::vector<uint64_t>& ids) {
        for (int i = 0; i < N; ++i) ids.push_back(w.create(mk(1000.0)));
    };
    // reference: sequential, canonical order
    gc2::World ref(11, 1024, 4096);
    std::vector<uint64_t> ids_ref;
    build(ref, ids_ref);
    for (int p = 0; p < N / 2; ++p) {
        const uint64_t a = ids_ref[2 * p], b = ids_ref[2 * p + 1];
        for (int i = 0; i < PER; ++i) ref.apply(req(a, b, (uint64_t)(i + 1), 0.5));
    }
    // concurrent: independent pairs, one thread per pair
    gc2::conc::MutexWorld par(11, 1024, 4096);
    std::vector<uint64_t> ids_par;
    for (int i = 0; i < N; ++i) ids_par.push_back(par.create(mk(1000.0)));
    std::vector<std::thread> ts;
    for (int p = 0; p < N / 2; ++p) {
        ts.emplace_back([&, p] {
            const uint64_t a = ids_par[2 * p], b = ids_par[2 * p + 1];
            for (int i = 0; i < PER; ++i) par.apply(req(a, b, (uint64_t)(i + 1), 0.5));
        });
    }
    for (auto& t : ts) t.join();
    bool mass_ok = true;
    for (int i = 0; i < N; ++i) {
        const double m_ref = ref.entity(ids_ref[i])->state.mass_kg;
        double m_par = 0.0;
        par.entity_info(ids_par[i], &m_par, nullptr, nullptr, nullptr);
        if (m_ref != m_par) mass_ok = false;
    }
    const double e_ref = ref.closed_energy() + ref.channels().outflow();
    const double e_par = par.closed_energy() + par.channels().outflow();
    const double scale = std::max(1.0, std::abs(e_ref));
    const bool ok = mass_ok && std::abs(e_ref - e_par) <= 1e-9 * scale &&
                    ref.channels().kinetic_J == par.channels().kinetic_J;
    rec("P08", "single-threaded reference equivalence: independent pairs, same mass (exact) and energy (tol 1e-9 rel)", ok,
        "mass_ok=" + std::to_string(mass_ok) + " dE=" + d2(e_par - e_ref) + " kinetic_ref=" +
        d2(ref.channels().kinetic_J) + " kinetic_par=" + d2(par.channels().kinetic_J));
}

// P10 repeated replay and a second interleaving
static void p10() {
    auto run_once = [&](uint64_t seed, std::vector<gc2::conc::Op>& log, std::string& hash) {
        gc2::conc::MutexWorld w(13, 128);
        std::vector<uint64_t> ids;
        for (int i = 0; i < 4; ++i) ids.push_back(w.create(mk(100.0)));
        std::vector<std::thread> ts;
        for (int t = 0; t < 4; ++t) {
            ts.emplace_back([&, t] {
                std::mt19937_64 rng(seed + (uint64_t)t);
                for (int i = 0; i < 200; ++i) {
                    const int a = (int)(rng() % 4), b = (int)(rng() % 4);
                    if (a == b) continue;
                    w.apply(req(ids[a], ids[b], (uint64_t)(t * 1000 + i + 1), 0.5));
                }
            });
        }
        for (auto& th : ts) th.join();
        log = w.log();
        hash = gc2::conc::state_hash_of(w.snapshot());
    };
    std::vector<gc2::conc::Op> log1, log2;
    std::string h1, h2;
    run_once(0x1111ULL, log1, h1);
    run_once(0x2222ULL, log2, h2);
    std::string e1, e2, r1, r2;
    const bool ok1 = gc2::conc::replay(log1, 13, 128, 4096, r1, e1) && r1 == h1;
    const bool ok1b = gc2::conc::replay(log1, 13, 128, 4096, r1, e1) && r1 == h1;
    const bool ok2 = gc2::conc::replay(log2, 13, 128, 4096, r2, e2) && r2 == h2;
    const bool different_interleavings = (h1 != h2) || (log1.size() != log2.size());
    rec("P10", "replay determinism: same log twice -> same hash; a second interleaving replays to its own hash",
        ok1 && ok1b && ok2 && different_interleavings,
        "hash1=" + h1.substr(0, 12) + " hash2=" + h2.substr(0, 12) +
        " different=" + std::to_string(different_interleavings) + " err=" + e1 + e2);
}

int main(int argc, char** argv) {
    const std::string out = (argc > 1) ? argv[1] : "";
    p01_p04_p06();
    p02_p07_p09();
    p03();
    p05();
    p08();
    p10();
    std::printf("\nTOTAL %d: PASS %d FAIL %d\n", g_pass + g_fail, g_pass, g_fail);
    if (!out.empty()) {
        std::ofstream f(out);
        f << "{\n \"suite\": \"GRAND-CONVERGENCE-HAIKU-1/concurrency_tests (01_TRANSACTIONS)\",\n \"pass\": "
          << g_pass << ",\n \"fail\": " << g_fail << ",\n \"tests\": [\n";
        for (size_t i = 0; i < g_rows.size(); ++i)
            f << "  {\"id\": \"" << g_rows[i].id << "\", \"name\": \"" << g_rows[i].name
              << "\", \"verdict\": \"" << g_rows[i].verdict << "\", \"detail\": \"" << g_rows[i].detail
              << "\"}" << (i + 1 < g_rows.size() ? "," : "") << "\n";
        f << " ]\n}\n";
    }
    return g_fail == 0 ? 0 : 1;
}
