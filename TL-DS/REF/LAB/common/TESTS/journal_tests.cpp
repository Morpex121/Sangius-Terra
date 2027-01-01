// GRAND-CONVERGENCE-HAIKU-1 · TESTS/journal_tests.cpp · 01_TRANSACTIONS item 2
//
// Bounded idempotency journal: per source, per source generation (epoch of the
// holder), window W, source bound S, watermark persistence, crash/restart.
//
//   J01 too_old: evicted seq is refused forever, state/revision untouched
//   J02 out-of-order with gaps: each used seq applied once
//   J03 source deletion: old identity -> owner_dead; journal tombstoned; new
//       generation has its own seq space
//   J04 restart: snapshot/restore keeps state, epoch, watermark and the window
//   J05 crash window: a `pending` record after restart is refused (never re-applied)
//   J06 journal bound by sources: max_sources tombstones the LRU source (watermark
//       kept, window dropped); old seq -> too_old; new seq still works
//   J07 tombstone/floor survives serialize/deserialize (V2 format)
//   J08 dead-source entries are reclaimed when room is needed; replay still refused
//   J09 V1 journal text (00_RECOVERY format) is still accepted
//   J10 corrupt journal texts are rejected and leave the target log unchanged
//   J11 old operation is never re-applied after many newer operations (no forgetting)
//
// Tolerances: mass exact on refusals (no arithmetic); state equality bitwise.
//
// Build: g++ -std=c++20 -O2 -ffp-contract=off -fno-fast-math \
//        -I base/project/Source/Game/AM/Convergence -I SOURCE TESTS/journal_tests.cpp -o journal_tests
// Run:   ./journal_tests out.json
#include "gc2.hpp"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <limits>
#include <string>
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

static uct::State mk(double m, double U = 1000.0, double q = 0.0) {
    uct::State s;
    s.mass_kg = m; s.internal_energy_J = U; s.charge_C = q;
    s.temperature_K = 300.0; s.volume_m3 = 0.01;
    return s;
}
static gc2::Request req(uint64_t a, uint64_t b, uint64_t seq, double m) {
    gc2::Request r; r.src = a; r.dst = b; r.seq = seq; r.mass_kg = m; return r;
}

// J01
static void j01() {
    gc2::World w(1, /*window=*/8);
    const uint64_t a = w.create(mk(1000.0)), b = w.create(mk(1000.0));
    for (uint64_t s = 1; s <= 20; ++s) w.apply(req(a, b, s, 1.0));
    const double m0 = w.entity(a)->state.mass_kg;
    const uint64_t r0 = w.entity(a)->revision;
    const uint64_t old_hits = w.idem().too_old_hits();
    const gc2::Code c_old = w.apply(req(a, b, 5, 1.0));       // evicted (hwm=20, W=8)
    const gc2::Code c_old_other = w.apply(req(a, b, 5, 7.0)); // same old seq, other payload
    const bool ok = c_old == gc2::Code::too_old && c_old_other == gc2::Code::too_old &&
                    w.entity(a)->state.mass_kg == m0 && w.entity(a)->revision == r0 &&
                    w.idem().too_old_hits() == old_hits + 2 &&
                    w.idem().entries() <= 8 && w.idem().entries() == 8;
    rec("J01", "too_old: evicted seq refused (both payloads), state/revision untouched, window bound", ok,
        "old=" + cn(c_old) + " other=" + cn(c_old_other) + " entries=" +
        std::to_string(w.idem().entries()));
}

// J02
static void j02() {
    gc2::World w(1, 16);
    const uint64_t a = w.create(mk(100.0)), b = w.create(mk(100.0));
    const uint64_t seqs[6] = {9, 2, 7, 2, 9, 4};
    gc2::Code c[6];
    for (int i = 0; i < 6; ++i) c[i] = w.apply(req(a, b, seqs[i], 1.0));
    const bool ok = c[0] == gc2::Code::ok && c[1] == gc2::Code::ok && c[2] == gc2::Code::ok &&
                    c[3] == gc2::Code::ok && c[4] == gc2::Code::ok && c[5] == gc2::Code::ok &&
                    w.entity(a)->state.mass_kg == 96.0;
    rec("J02", "out-of-order with gaps: four distinct seqs applied once, replays no-op", ok,
        "mass_a=" + d2(w.entity(a)->state.mass_kg) + " entries=" + std::to_string(w.idem().entries()));
}

// J03
static void j03() {
    gc2::World w(1, 16);
    const uint64_t a = w.create(mk(100.0)), b = w.create(mk(100.0));
    const gc2::Code c1 = w.apply(req(a, b, 5, 1.0));
    const double mb0 = w.entity(b)->state.mass_kg;
    const gc2::Code cd = w.destroy(a);
    const size_t dead = w.idem().dead_sources();
    const gc2::Code c_old = w.apply(req(a, b, 5, 1.0));       // dead source, same seq
    const gc2::Code c_new = w.apply(req(a, b, 6, 1.0));       // dead source, new seq
    const uint64_t a2 = w.create(mk(100.0));
    const gc2::Code c2 = w.apply(req(a2, b, 5, 2.0));         // new identity, same seq
    const bool ok = c1 == gc2::Code::ok && cd == gc2::Code::ok && dead >= 1 &&
                    c_old == gc2::Code::owner_dead && c_new == gc2::Code::owner_dead &&
                    c2 == gc2::Code::ok && w.entity(b)->state.mass_kg == mb0 + 2.0 &&
                    w.entity(a2)->state.mass_kg == 98.0;
    rec("J03", "source deletion: old identity owner_dead (journal tombstoned); new generation has own seq space", ok,
        "old=" + cn(c_old) + " new=" + cn(c_new) + " dead_sources=" + std::to_string(dead));
}

// J04
static void j04() {
    gc2::World w(1, 16);
    const uint64_t a = w.create(mk(1000.0)), b = w.create(mk(1000.0));
    for (uint64_t s = 1; s <= 30; ++s) w.apply(req(a, b, s, 1.0));
    const std::string snap = w.snapshot();
    gc2::World w2(0, 16);
    std::string err;
    const bool restored = w2.restore(snap, err);
    const bool same_snap = w2.snapshot() == snap;
    const bool same_entity = w2.entity(a) && w2.entity(b) &&
                             w2.entity(a)->state.mass_kg == w.entity(a)->state.mass_kg &&
                             w2.entity(a)->revision == w.entity(a)->revision &&
                             w2.entity(a)->generation == w.entity(a)->generation &&
                             w2.entity(b)->state.mass_kg == w.entity(b)->state.mass_kg;
    const uint64_t gen_a = w2.entity(a)->generation;
    // watermark survived: seq 10 is evicted -> too_old; seq 25 is in the window -> replay
    gc2::Code stored = gc2::Code::ok;
    const auto lk_old = w2.idem().lookup(a, gen_a, 10, gc2::make_payload(req(a, b, 10, 1.0)), &stored);
    gc2::Code st25 = gc2::Code::ok;
    const auto lk_25 = w2.idem().lookup(a, gen_a, 25, gc2::make_payload(req(a, b, 25, 1.0)), &st25);
    const gc2::Code c_old = w2.apply(req(a, b, 10, 1.0));
    const gc2::Code c_25 = w2.apply(req(a, b, 25, 1.0));
    const gc2::Code c_25x = w2.apply(req(a, b, 25, 2.0));
    const gc2::Code c_31 = w2.apply(req(a, b, 31, 1.0));
    const bool ok = restored && same_snap && same_entity &&
                    lk_old == gc2::IdemLog::Lookup::too_old && lk_25 == gc2::IdemLog::Lookup::replay &&
                    st25 == gc2::Code::ok && c_old == gc2::Code::too_old && c_25 == gc2::Code::ok &&
                    c_25x == gc2::Code::payload_mismatch && c_31 == gc2::Code::ok &&
                    w2.entity(a)->state.mass_kg == 1000.0 - 31.0;
    rec("J04", "restart: snapshot/restore keeps state, epoch, watermark; old too_old, replay ok, new seq ok", ok,
        "restored=" + std::to_string(restored) + " same_snap=" + std::to_string(same_snap) +
        " old=" + cn(c_old) + " replay=" + cn(c_25) + " conflict=" + cn(c_25x) +
        " next=" + cn(c_31) + " err=" + err);
}

// J05
static void j05() {
    gc2::World w(1, 16);
    const uint64_t a = w.create(mk(100.0)), b = w.create(mk(100.0));
    auto br = w.begin(req(a, b, 7, 2.0));
    const bool pending = br.code == gc2::Code::ok && w.pending_count() == 1;
    const std::string snap = w.snapshot();
    gc2::World w2(0, 16);
    std::string err;
    const bool restored = w2.restore(snap, err);
    const double m0 = w2.entity(a)->state.mass_kg;
    const gc2::Code c_replay = w2.apply(req(a, b, 7, 2.0));      // journal says pending
    const gc2::Code c_commit = w2.commit(br.ticket);              // ticket is gone
    const gc2::Code c_new = w2.apply(req(a, b, 8, 2.0));         // new seq works
    const bool ok = pending && restored && c_replay == gc2::Code::pending &&
                    c_commit == gc2::Code::ticket_invalid && c_new == gc2::Code::ok &&
                    w2.entity(a)->state.mass_kg == m0 - 2.0 && m0 == 100.0;
    rec("J05", "crash window: pending record after restart -> pending (refused), old ticket invalid, new seq ok", ok,
        "replay=" + cn(c_replay) + " commit=" + cn(c_commit) + " new=" + cn(c_new));
}

// J06
static void j06() {
    gc2::World w(1, /*window=*/8, /*max_sources=*/4);
    const uint64_t sink = w.create(mk(1e6));
    std::vector<uint64_t> srcs;
    for (int i = 0; i < 10; ++i) {
        const uint64_t s = w.create(mk(100.0));
        srcs.push_back(s);
        for (uint64_t q = 1; q <= 3; ++q) w.apply(req(s, sink, q, 1.0));
    }
    const size_t ns = w.idem().sources();
    const size_t ntombs = w.idem().tombstones();
    // source 0 was tombstoned (max_sources = 4): its old seq 2 -> too_old, never re-applied
    const double m0 = w.entity(srcs[0])->state.mass_kg;
    const uint64_t r0 = w.entity(srcs[0])->revision;
    const gc2::Code c_old = w.apply(req(srcs[0], sink, 2, 1.0));
    const bool unchanged = w.entity(srcs[0])->state.mass_kg == m0 &&
                           w.entity(srcs[0])->revision == r0;
    // a new seq above the watermark is fresh and applies
    const gc2::Code c_new = w.apply(req(srcs[0], sink, 4, 1.0));
    const bool ok = ns <= 4 && ntombs >= 1 && w.idem().floors() >= 1 && c_old == gc2::Code::too_old &&
                    unchanged && c_new == gc2::Code::ok &&
                    w.entity(srcs[0])->state.mass_kg == m0 - 1.0 && w.idem().sources() <= 4;
    rec("J06", "journal bound by sources: max_sources=4 tombstones LRU (watermark kept); old seq too_old, new ok", ok,
        "sources=" + std::to_string(ns) + " tombstones=" + std::to_string(ntombs) +
        " old=" + cn(c_old) + " new=" + cn(c_new) + " m0=" + d2(m0));
}

// J07
static void j07() {
    gc2::World w(1, 8, 4);
    const uint64_t sink = w.create(mk(1e6));
    uint64_t first = 0;
    for (int i = 0; i < 8; ++i) {
        const uint64_t s = w.create(mk(100.0));
        if (i == 0) first = s;
        for (uint64_t q = 1; q <= 2; ++q) w.apply(req(s, sink, q, 1.0));
    }
    const std::string blob = w.idem().serialize();
    gc2::IdemLog log2;
    std::string err;
    const bool parsed = log2.deserialize(blob, err);
    const uint64_t gen = w.entity(first)->generation;
    gc2::Code st = gc2::Code::ok;
    const auto lk = log2.lookup(first, gen, 1, gc2::make_payload(req(first, sink, 1, 1.0)), &st);
    gc2::Code st2 = gc2::Code::ok;
    const auto lk_new = log2.lookup(first, gen, 3, gc2::make_payload(req(first, sink, 3, 1.0)), &st2);
    const bool ok = parsed && lk == gc2::IdemLog::Lookup::too_old &&
                    lk_new == gc2::IdemLog::Lookup::fresh &&
                    log2.floors() >= 1 && log2.max_sources() == 4;
    rec("J07", "tombstone/floor survives serialize->deserialize (V2): old seq too_old, seq above hwm fresh", ok,
        "parsed=" + std::to_string(parsed) + " lookup=" + std::to_string((int)lk) +
        " new=" + std::to_string((int)lk_new) + " err=" + err);
}

// J08
static void j08() {
    gc2::World w(1, 8, 4);
    const uint64_t sink = w.create(mk(1e6));
    std::vector<uint64_t> srcs;
    for (int i = 0; i < 6; ++i) {
        const uint64_t s = w.create(mk(100.0));
        srcs.push_back(s);
        w.apply(req(s, sink, 1, 1.0));
    }
    // destroy two sources -> their journal entries become dead tombstones
    const uint64_t d0 = srcs[0], d1 = srcs[1];
    const gc2::Code cd0 = w.destroy(d0), cd1 = w.destroy(d1);
    const size_t dead_before = w.idem().dead_sources();
    // add new sources so that room must be made; dead entries should be reclaimed first
    for (int i = 0; i < 6; ++i) {
        const uint64_t s = w.create(mk(100.0));
        w.apply(req(s, sink, 1, 1.0));
    }
    const bool bounded = w.idem().sources() <= 4;
    const gc2::Code c_dead_replay = w.apply(req(d0, sink, 1, 1.0));
    const bool ok = cd0 == gc2::Code::ok && cd1 == gc2::Code::ok && dead_before >= 2 && bounded &&
                    c_dead_replay == gc2::Code::owner_dead;
    rec("J08", "dead-source tombstones are reclaimed for room; destroyed id still owner_dead (no re-apply)", ok,
        "dead_before=" + std::to_string(dead_before) + " sources_now=" +
        std::to_string(w.idem().sources()) + " replay=" + cn(c_dead_replay));
}

// J09 V1 format compatibility
static void j09() {
    // build a GC2IDEM1 text by hand: window 8, 1 source, 3 entries
    gc2::Request r1 = req(11, 22, 1, 1.0), r2 = req(11, 22, 2, 1.0), r3 = req(11, 22, 3, 1.0);
    const gc2::PayloadKey k1 = gc2::make_payload(r1), k2 = gc2::make_payload(r2), k3 = gc2::make_payload(r3);
    auto line = [](uint64_t seq, const gc2::PayloadKey& k) {
        char b[512];
        std::snprintf(b, sizeof b, "%llu %llu %llu %llu %llu %llu %llu %llu %llu %llu %d\n",
                      (unsigned long long)seq, (unsigned long long)k.mass_bits,
                      (unsigned long long)k.charge_bits, (unsigned long long)k.u_bits,
                      (unsigned long long)k.dst, (unsigned long long)k.exp_rev_src,
                      (unsigned long long)k.exp_rev_dst, (unsigned long long)k.exp_gen_src,
                      (unsigned long long)k.exp_gen_dst, (unsigned long long)k.exp_epoch, 0);
        return std::string(b);
    };
    std::string body = "GC2IDEM1\n8\n1\n11 77 3 3\n";
    body += line(1, k1) + line(2, k2) + line(3, k3);
    char tail[32];
    std::snprintf(tail, sizeof tail, "%016llx\n", (unsigned long long)gc2::IdemLog::fnv(body));
    const std::string text = body + tail;
    gc2::IdemLog log;
    std::string err;
    const bool parsed = log.deserialize(text, err);
    gc2::Code st = gc2::Code::ok;
    const auto lk = log.lookup(11, 77, 2, k2, &st);
    gc2::Code stc = gc2::Code::ok;
    const auto lk_conf = log.lookup(11, 77, 2, gc2::make_payload(req(11, 22, 2, 9.0)), &stc);
    const auto lk_new = log.lookup(11, 77, 9, k1, &st);
    const bool ok = parsed && lk == gc2::IdemLog::Lookup::replay && st == gc2::Code::ok &&
                    lk_conf == gc2::IdemLog::Lookup::conflict &&
                    lk_new == gc2::IdemLog::Lookup::fresh && log.window() == 8;
    rec("J09", "V1 (00_RECOVERY) journal text still accepted; window/entries parsed", ok,
        "parsed=" + std::to_string(parsed) + " err=" + err + " lookup=" + std::to_string((int)lk));
}

// J10 corrupt texts
static void j10() {
    gc2::World w(1, 8);
    const uint64_t a = w.create(mk(100.0)), b = w.create(mk(100.0));
    for (uint64_t s = 1; s <= 6; ++s) w.apply(req(a, b, s, 1.0));
    const std::string good = w.idem().serialize();
    gc2::IdemLog probe;
    std::string err;
    auto rejected = [&](const std::string& text) {
        gc2::IdemLog fresh;
        std::string e;
        return !fresh.deserialize(text, e) && fresh.sources() == 0;
    };
    std::string bad1 = good; bad1[bad1.size() / 2] ^= 1;              // checksum mismatch
    std::string bad2 = good.substr(0, good.size() / 2);               // truncated
    std::string bad3 = good; bad3.replace(0, 8, "GC2IDEM9");          // magic + checksum
    // V2 with entry below floor: craft by hand
    gc2::Request r1 = req(a, b, 1, 1.0);
    const gc2::PayloadKey k1 = gc2::make_payload(r1);
    char ent[512];
    std::snprintf(ent, sizeof ent, "1 %llu %llu %llu %llu %llu %llu %llu %llu %llu %d\n",
                  (unsigned long long)k1.mass_bits, (unsigned long long)k1.charge_bits,
                  (unsigned long long)k1.u_bits, (unsigned long long)k1.dst,
                  (unsigned long long)k1.exp_rev_src, (unsigned long long)k1.exp_rev_dst,
                  (unsigned long long)k1.exp_gen_src, (unsigned long long)k1.exp_gen_dst,
                  (unsigned long long)k1.exp_epoch, 0);
    // V2 layout: "GC2IDEM2\n<window> <max_sources> <clock>\n<nsources>\n"
    //            "<src> <gen> <hwm> <n> <last>\n" <n entries> "<nfloors>\n" <floors>
    std::string body = "GC2IDEM2\n8 4 1\n1\n" + std::to_string(a) + " 1 5 1 1\n" + ent + "1\n" +
                       std::to_string(a) + " 1 5\n";
    char tail[32];
    std::snprintf(tail, sizeof tail, "%016llx\n", (unsigned long long)gc2::IdemLog::fnv(body));
    const std::string bad4 = body + tail;                             // entry seq 1 <= floor 5
    // seq above hwm (hwm = 0, entry seq 1)
    body = "GC2IDEM2\n8 4 1\n1\n" + std::to_string(a) + " 1 0 1 1\n" + ent + "0\n";
    std::snprintf(tail, sizeof tail, "%016llx\n", (unsigned long long)gc2::IdemLog::fnv(body));
    const std::string bad5 = body + tail;
    // too many sources: ns = 5 > max_sources = 4
    body = "GC2IDEM2\n8 4 1\n5\n";
    for (int i = 0; i < 5; ++i) body += std::to_string(100 + i) + " 1 1 0 1\n";
    body += "0\n";
    std::snprintf(tail, sizeof tail, "%016llx\n", (unsigned long long)gc2::IdemLog::fnv(body));
    const std::string bad6 = body + tail;
    const bool ok = rejected(bad1) && rejected(bad2) && rejected(bad3) && rejected(bad4) &&
                    rejected(bad5) && rejected(bad6) && !rejected(good);
    (void)probe;
    rec("J10", "corrupt journal rejected (checksum, truncation, magic, below-floor, above-hwm, too many sources)", ok,
        "bad1..6 rejected=" + std::to_string(rejected(bad1)) + std::to_string(rejected(bad2)) +
        std::to_string(rejected(bad3)) + std::to_string(rejected(bad4)) + std::to_string(rejected(bad5)) +
        std::to_string(rejected(bad6)));
}

// J11 never forget an old operation
static void j11() {
    gc2::World w(1, /*window=*/8);
    const uint64_t a = w.create(mk(10000.0)), b = w.create(mk(10000.0));
    for (uint64_t s = 1; s <= 100; ++s) w.apply(req(a, b, s, 1.0));
    const double m100 = w.entity(a)->state.mass_kg;
    // 5000 new operations; seq 50 must stay too_old the whole time
    bool ever_applied = false;
    for (uint64_t s = 101; s <= 5100; ++s) {
        if (w.apply(req(a, b, s, 1.0)) != gc2::Code::ok) ever_applied = true;
        if (s % 500 == 0) {
            const gc2::Code c = w.apply(req(a, b, 50, 1.0));
            if (c != gc2::Code::too_old) ever_applied = true;
        }
    }
    const gc2::Code c50 = w.apply(req(a, b, 50, 1.0));
    const bool ok = !ever_applied && c50 == gc2::Code::too_old &&
                    w.entity(a)->state.mass_kg == m100 - 5000.0 &&
                    w.idem().entries() <= 8;
    rec("J11", "old operation is never re-applied: seq 50 stays too_old across 5000 newer ops", ok,
        "c50=" + cn(c50) + " mass_a=" + d2(w.entity(a)->state.mass_kg) +
        " entries=" + std::to_string(w.idem().entries()));
}

// J12 — floor map cap (proven memory bound): records <= max_sources*window,
// floor entries <= floors_cap.  When the floor map is full and the LRU victim
// has no floor slot, a NEW source is refused too_old BEFORE any mutation (fail
// closed); old evicted seqs stay too_old; windowed sources keep working.
static void j12() {
    gc2::World w(1, /*window=*/8, /*max_sources=*/2, /*floors_cap=*/3);
    const uint64_t sink = w.create(mk(1e6));
    std::vector<uint64_t> srcs;
    gc2::Code last_code = gc2::Code::ok;
    for (int i = 0; i < 6; ++i) {
        const uint64_t s = w.create(mk(100.0));
        srcs.push_back(s);
        last_code = w.apply(req(s, sink, 1, 1.0));
        w.apply(req(s, sink, 2, 1.0));
    }
    const size_t fl = w.idem().floor_entries();
    const size_t ns = w.idem().sources();
    const bool bounded = fl <= 3 && ns <= 2 && w.idem().entries() <= 2 * 8;
    // srcs[5] was refused fail-closed: never applied, never journaled
    const bool s5_untouched = w.entity(srcs[5])->state.mass_kg == 100.0 &&
                              w.entity(srcs[5])->revision == 1;
    const gc2::Code c_s5 = w.apply(req(srcs[5], sink, 1, 1.0));     // still refused
    const gc2::Code c_s5b = w.apply(req(srcs[5], sink, 9, 1.0));
    // an evicted source (srcs[0]): old seq 1 -> too_old; new seq 3 -> too_old (no re-apply)
    const double m0 = w.entity(srcs[0])->state.mass_kg;
    const uint64_t r0 = w.entity(srcs[0])->revision;
    const gc2::Code c_old = w.apply(req(srcs[0], sink, 1, 1.0));
    const gc2::Code c_new = w.apply(req(srcs[0], sink, 3, 1.0));
    const bool untouched = w.entity(srcs[0])->state.mass_kg == m0 && w.entity(srcs[0])->revision == r0;
    // the live windowed source srcs[4] still works: replay ok, next seq ok
    const uint64_t live = srcs[4];
    const gc2::Code c_live_replay = w.apply(req(live, sink, 2, 1.0));
    const gc2::Code c_live_next = w.apply(req(live, sink, 3, 1.0));
    const bool ok = last_code == gc2::Code::too_old && bounded && s5_untouched &&
                    c_s5 == gc2::Code::too_old && c_s5b == gc2::Code::too_old &&
                    c_old == gc2::Code::too_old && c_new == gc2::Code::too_old && untouched &&
                    c_live_replay == gc2::Code::ok && c_live_next == gc2::Code::ok;
    rec("J12", "floor cap: bounded (floors<=cap, sources<=max, records<=max*window); new source refused fail-closed; windowed works", ok,
        "floors=" + std::to_string(fl) + " sources=" + std::to_string(ns) + " last_code=" + cn(last_code) +
        " s5_untouched=" + std::to_string(s5_untouched) + " old=" + cn(c_old) + " new=" + cn(c_new) +
        " live=" + cn(c_live_next));
}

// J13 — a journal restored with saturated=1 (V3 header) fails closed: every
// source without a live window is too_old, can_record() is false, put() stores
// nothing.  (Kills the mutant that drops the saturated check in can_record.)
static void j13() {
    std::string body = "GC2IDEM3\n8 4 1 4 1\n0\n0\n";
    char tail[32];
    std::snprintf(tail, sizeof tail, "%016llx\n", (unsigned long long)gc2::IdemLog::fnv(body));
    gc2::IdemLog log;
    std::string err;
    const bool parsed = log.deserialize(body + tail, err);
    gc2::Request r = req(11, 22, 1, 1.0);
    const gc2::PayloadKey pk = gc2::make_payload(r);
    const auto lk = log.lookup(11, 1, 1, pk);
    const bool can = log.can_record(11, 1);
    const bool stored = log.put(11, 1, 1, pk, gc2::Code::ok);
    const bool ok = parsed && log.saturated() && lk == gc2::IdemLog::Lookup::too_old && !can && !stored &&
                    log.sources() == 0;
    rec("J13", "restored saturated journal fails closed: lookup too_old, can_record=false, put stores nothing", ok,
        "parsed=" + std::to_string(parsed) + " saturated=" + std::to_string(log.saturated()) +
        " lookup=" + std::to_string((int)lk) + " can_record=" + std::to_string(can) +
        " put=" + std::to_string(stored) + " err=" + err);
}

// J14 — the exchange journal is bounded the same way (per entity, generation):
// when its floor map is full a new entity's exchange is refused too_old BEFORE
// any mutation (fail closed), and the entity's U is untouched.
static void j14() {
    gc2::World w(1, /*window=*/8, /*max_sources=*/2, /*floors_cap=*/3);
    std::vector<uint64_t> ids;
    for (int i = 0; i < 6; ++i) ids.push_back(w.create(mk(1000.0)));
    std::vector<gc2::Code> c;
    for (int i = 0; i < 6; ++i) {
        gc2::Exchange ex; ex.entity = ids[i]; ex.seq = 1; ex.energy_J = 10.0;
        ex.channel = gc2::ExchangeChannel::heat_in;
        c.push_back(w.exchange(ex));
    }
    const bool ok = c[0] == gc2::Code::ok && c[1] == gc2::Code::ok && c[2] == gc2::Code::ok &&
                    c[3] == gc2::Code::ok && c[4] == gc2::Code::ok && c[5] == gc2::Code::too_old &&
                    w.entity(ids[4])->state.internal_energy_J == 1010.0 &&
                    w.entity(ids[5])->state.internal_energy_J == 1000.0 &&
                    w.exchange_idem().floor_entries() <= 3 && w.exchange_idem().sources() <= 2;
    rec("J14", "exchange journal bound: saturated floor map refuses a new entity too_old, U untouched", ok,
        "c4=" + cn(c[4]) + " c5=" + cn(c[5]) + " U4=" + d2(w.entity(ids[4])->state.internal_energy_J) +
        " floors=" + std::to_string(w.exchange_idem().floor_entries()));
}

int main(int argc, char** argv) {
    const std::string out = (argc > 1) ? argv[1] : "";
    j01(); j02(); j03(); j04(); j05(); j06(); j07(); j08(); j09(); j10(); j11(); j12(); j13(); j14();
    std::printf("\nTOTAL %d: PASS %d FAIL %d\n", g_pass + g_fail, g_pass, g_fail);
    if (!out.empty()) {
        std::ofstream f(out);
        f << "{\n \"suite\": \"GRAND-CONVERGENCE-HAIKU-1/journal_tests (01_TRANSACTIONS)\",\n \"pass\": "
          << g_pass << ",\n \"fail\": " << g_fail << ",\n \"tests\": [\n";
        for (size_t i = 0; i < g_rows.size(); ++i)
            f << "  {\"id\": \"" << g_rows[i].id << "\", \"name\": \"" << g_rows[i].name
              << "\", \"verdict\": \"" << g_rows[i].verdict << "\", \"detail\": \"" << g_rows[i].detail
              << "\"}" << (i + 1 < g_rows.size() ? "," : "") << "\n";
        f << " ]\n}\n";
    }
    return g_fail == 0 ? 0 : 1;
}
