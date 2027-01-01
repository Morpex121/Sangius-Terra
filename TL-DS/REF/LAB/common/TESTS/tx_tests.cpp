// GRAND-CONVERGENCE-HAIKU-1 · TESTS/tx_tests.cpp · 01_TRANSACTIONS item 1
//
// Transaction invariants of gc2.hpp against the REAL uct.hpp API:
//   T01 alias / self-transfer refused
//   T02 ABA (generation reuse on the same id) refused
//   T03 forged ticket refused (random id, wrong world, wrong epoch, zero id, reused id)
//   T04 stale revision refused (apply + commit)
//   T05 stale generation refused (apply + commit)
//   T06 revision wrap refused (UINT64_MAX on src / dst; no wrap at commit)
//   T07 epoch saturation fails closed (new in 01_TRANSACTIONS)
//   T08 replay / payload conflict / seq 0
//   T09 partial commit impossible (stale commit and channel-overflow commit leave no trace)
//   T10 exception safety: commit is noexcept, begin refusal leaves no pending, no public Prepared
//   T11 lifecycle: abort, double commit, cross-world, destroy, retire
//   T12 out-of-order / gaps inside the window
//
// Tolerances (units):
//   mass:   absolute 1e-12 kg on the pair sum, 1e-12 * max(1, m) on a holder
//   energy: 1e-11 * max(1, |E|) J on the closed+outflow ledger
//   state equality in T09/T12: exact bitwise (no arithmetic happened on refusal)
//
// Build: g++ -std=c++20 -O2 -ffp-contract=off -fno-fast-math \
//        -I base/project/Source/Game/AM/Convergence -I SOURCE TESTS/tx_tests.cpp -o tx_tests
// Run:   ./tx_tests out.json
#include "gc2.hpp"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <limits>
#include <string>
#include <type_traits>
#include <utility>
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

static uct::State mk(double m, uct::Vec3 com = {}, uct::Vec3 P = {}, double U = 1000.0,
                     double q = 0.0) {
    uct::State s;
    s.mass_kg = m; s.com_m = com; s.momentum_kgms = P; s.internal_energy_J = U; s.charge_C = q;
    s.temperature_K = 300.0; s.volume_m3 = 0.01;
    return s;
}
static gc2::Request req(uint64_t a, uint64_t b, uint64_t seq, double m, double q = 0.0, double u = 0.0) {
    gc2::Request r; r.src = a; r.dst = b; r.seq = seq; r.mass_kg = m; r.charge_C = q;
    r.internal_energy_J = u; return r;
}
static bool same_state(const uct::State& a, const uct::State& b) {
    return a.mass_kg == b.mass_kg && a.com_m.x == b.com_m.x && a.com_m.y == b.com_m.y &&
           a.com_m.z == b.com_m.z && a.momentum_kgms.x == b.momentum_kgms.x &&
           a.momentum_kgms.y == b.momentum_kgms.y && a.momentum_kgms.z == b.momentum_kgms.z &&
           a.angular_momentum_kgm2s.x == b.angular_momentum_kgm2s.x &&
           a.angular_momentum_kgm2s.y == b.angular_momentum_kgm2s.y &&
           a.angular_momentum_kgm2s.z == b.angular_momentum_kgm2s.z &&
           a.internal_energy_J == b.internal_energy_J && a.charge_C == b.charge_C &&
           a.inertia_kgm2.m[0][0] == b.inertia_kgm2.m[0][0] &&
           a.inertia_kgm2.m[1][1] == b.inertia_kgm2.m[1][1] &&
           a.inertia_kgm2.m[2][2] == b.inertia_kgm2.m[2][2] &&
           a.composition.size() == b.composition.size();
}

// T01 alias / self-transfer
static void t01() {
    gc2::World w(1, 16);
    const uint64_t a = w.create(mk(10.0));
    w.mark_ledger_baseline();
    const uct::State before = w.entity(a)->state;
    const uint64_t rev0 = w.entity(a)->revision;
    gc2::Code c_apply = w.apply(req(a, a, 1, 2.0));
    // begin() must not hand out a ticket for a self transfer either
    auto br = w.begin(req(a, a, 2, 2.0));
    const bool ok = c_apply == gc2::Code::self_transfer && br.code == gc2::Code::self_transfer &&
                    !br.ticket.valid() && w.entity(a)->revision == rev0 &&
                    same_state(w.entity(a)->state, before) && w.pending_count() == 0 &&
                    std::abs(w.ledger_residual()) < 1e-12;
    rec("T01", "alias/self-transfer refused by apply and begin; state, revision, ledger untouched", ok,
        "apply=" + cn(c_apply) + " begin=" + cn(br.code) + " mass=" + d2(w.entity(a)->state.mass_kg));
}

// T02 ABA: a live id whose generation changed between prepare and commit
static void t02() {
    gc2::World w(1, 16);
    const uint64_t a = w.create(mk(10.0)), b = w.create(mk(10.0));
    const uint64_t g0 = w.entity(a)->generation;
    auto br = w.begin(req(a, b, 1, 1.0));
    // simulate ABA: same numeric id, different generation (id reuse is impossible by design,
    // this hook proves the generation binding catches it anyway)
    w.force_generation_for_test(a, g0 + 7);
    const gc2::Code c_commit = w.commit(br.ticket);
    gc2::Request r2 = req(a, b, 2, 1.0); r2.expect_gen_src = g0;
    const gc2::Code c_stale = w.apply(r2);
    gc2::Request r3 = req(a, b, 3, 1.0); r3.expect_gen_src = g0 + 7;
    const gc2::Code c_ok = w.apply(r3);
    const bool ok = c_commit == gc2::Code::stale_generation &&
                    c_stale == gc2::Code::stale_generation && c_ok == gc2::Code::ok &&
                    w.entity(a)->state.mass_kg == 9.0;
    rec("T02", "ABA: ticket and expect_gen_src bound to the generation (stale_generation)", ok,
        "commit=" + cn(c_commit) + " expect_old=" + cn(c_stale) + " expect_new=" + cn(c_ok));
}

// T03 forged ticket
static void t03() {
    gc2::World w(1, 16), w2(2, 16);
    const uint64_t a = w.create(mk(10.0)), b = w.create(mk(10.0));
    const uct::State s0 = w.entity(a)->state;
    const gc2::Code c_zero = w.commit(gc2::Ticket{});
    const gc2::Code c_rand = w.commit(gc2::Ticket{424242, w.world_id(), w.epoch()});
    const gc2::Code c_world = w.commit(gc2::Ticket{1, w.world_id() + 100, w.epoch()});
    const gc2::Code c_epoch = w.commit(gc2::Ticket{1, w.world_id(), w.epoch() + 5});
    // a real pending ticket of ANOTHER world cannot be committed here
    const uint64_t x = w2.create(mk(5.0)), y = w2.create(mk(5.0));
    auto p2 = w2.begin(req(x, y, 1, 1.0));
    const gc2::Code c_other = w.commit(p2.ticket);
    // a ticket whose id is in the used ring but is not pending -> ticket_used (after one real commit)
    auto p1 = w.begin(req(a, b, 1, 1.0));
    const gc2::Code c_ok = w.commit(p1.ticket);
    const gc2::Code c_used = w.commit(p1.ticket);
    // ticket with a valid-looking id but the wrong epoch of this world
    const gc2::Code c_epoch2 = w.commit(gc2::Ticket{p1.ticket.id, w.world_id(), p1.ticket.epoch});
    // an id that is not pending is ticket_invalid regardless of the epoch field:
    // the epoch is checked only after the ticket id is found in the pending table
    const bool ok = c_zero == gc2::Code::ticket_invalid && c_rand == gc2::Code::ticket_invalid &&
                    c_world == gc2::Code::ticket_wrong_world && c_epoch == gc2::Code::ticket_invalid &&
                    c_other == gc2::Code::ticket_wrong_world && c_ok == gc2::Code::ok &&
                    c_used == gc2::Code::ticket_used && c_epoch2 == gc2::Code::ticket_used &&
                    w.entity(a)->state.mass_kg == 9.0;
    (void)s0;
    rec("T03", "forged ticket: zero/random/foreign-world/foreign-world-pending/used all refused", ok,
        "zero=" + cn(c_zero) + " rand=" + cn(c_rand) + " world=" + cn(c_world) +
        " other=" + cn(c_other) + " used=" + cn(c_used));
}

// T04 stale revision
static void t04() {
    gc2::World w(1, 16);
    const uint64_t a = w.create(mk(10.0)), b = w.create(mk(10.0));
    const uint64_t ra = w.entity(a)->revision;
    auto p1 = w.begin(req(a, b, 1, 1.0));
    const gc2::Code c2 = w.apply(req(a, b, 2, 1.0));      // bumps a and b
    const gc2::Code c_commit = w.commit(p1.ticket);        // stale now
    gc2::Request r = req(a, b, 3, 1.0); r.expect_rev_src = ra; r.expect_rev_dst = w.entity(b)->revision;
    const gc2::Code c_apply = w.apply(r);
    const bool ok = c2 == gc2::Code::ok && c_commit == gc2::Code::stale_revision &&
                    c_apply == gc2::Code::stale_revision && w.entity(a)->state.mass_kg == 9.0 &&
                    w.entity(a)->revision == ra + 1;
    rec("T04", "stale revision: commit after a concurrent bump and expect_rev_src both refused", ok,
        "commit=" + cn(c_commit) + " apply=" + cn(c_apply) + " mass=" + d2(w.entity(a)->state.mass_kg));
}

// T05 stale generation via destroy/recreate (new id, new generation, old request dead)
static void t05() {
    gc2::World w(1, 16);
    const uint64_t a = w.create(mk(10.0)), b = w.create(mk(10.0));
    const uint64_t g0 = w.entity(a)->generation;
    const gc2::Code c1 = w.apply(req(a, b, 1, 1.0));
    const gc2::Code c_destroy = w.destroy(a);
    const uint64_t a2 = w.create(mk(10.0));
    const bool new_id = a2 != a;
    const bool new_gen = w.entity(a2)->generation != g0;
    gc2::Request old = req(a, b, 2, 1.0); old.expect_gen_src = g0;
    const gc2::Code c_old = w.apply(old);
    gc2::Request r2 = req(a2, b, 1, 2.0); r2.expect_gen_src = g0;   // wrong generation for a2
    const gc2::Code c_gen = w.apply(r2);
    gc2::Request r3 = req(a2, b, 2, 2.0);
    const gc2::Code c_new = w.apply(r3);
    const bool ok = c1 == gc2::Code::ok && c_destroy == gc2::Code::ok && new_id && new_gen &&
                    c_old == gc2::Code::owner_dead && c_gen == gc2::Code::stale_generation &&
                    c_new == gc2::Code::ok && w.entity(a2)->state.mass_kg == 8.0 &&
                    w.entity(b)->state.mass_kg == 13.0;
    rec("T05", "destroy/recreate: new id+generation; old request owner_dead, old gen stale_generation", ok,
        "old=" + cn(c_old) + " old_gen=" + cn(c_gen) + " new=" + cn(c_new));
}

// T06 revision wrap
static void t06() {
    gc2::World w(1, 16);
    const uint64_t a = w.create(mk(10.0)), b = w.create(mk(10.0));
    w.force_revision_for_test(a, std::numeric_limits<uint64_t>::max());
    const gc2::Code c_src = w.apply(req(a, b, 1, 1.0));
    const bool rev_kept = w.entity(a)->revision == std::numeric_limits<uint64_t>::max();
    w.force_revision_for_test(b, std::numeric_limits<uint64_t>::max());
    const gc2::Code c_dst = w.apply(req(a, b, 2, 1.0));
    // prepare a ticket, then push the revision to max: commit must refuse, not wrap
    gc2::World w2(2, 16);
    const uint64_t c = w2.create(mk(10.0)), d = w2.create(mk(10.0));
    auto p = w2.begin(req(c, d, 1, 1.0));
    w2.force_revision_for_test(c, std::numeric_limits<uint64_t>::max());
    const gc2::Code c_commit = w2.commit(p.ticket);
    const bool ok = c_src == gc2::Code::revision_exhausted && c_dst == gc2::Code::revision_exhausted &&
                    rev_kept && c_commit == gc2::Code::stale_revision &&
                    w2.entity(c)->revision == std::numeric_limits<uint64_t>::max() &&
                    w2.entity(c)->state.mass_kg == 10.0;
    rec("T06", "revision UINT64_MAX: apply refused (src and dst), commit refused, no wrap", ok,
        "src=" + cn(c_src) + " dst=" + cn(c_dst) + " commit=" + cn(c_commit) + " rev_kept=" +
        std::to_string(rev_kept));
}

// T07 epoch saturation fails closed (01_TRANSACTIONS fix; RED on gc2_before_01.hpp)
static void t07() {
    gc2::World w(1, 16);
    const uint64_t a = w.create(mk(10.0)), b = w.create(mk(10.0));
    // reach epoch max-1, prepare a ticket, then bump epoch to max (still trackable)
    w.force_epoch_for_test(std::numeric_limits<uint64_t>::max() - 1);
    auto p1 = w.begin(req(a, b, 1, 1.0));
    const uint64_t x = w.create(mk(1.0));          // epoch: max-1 -> max
    const bool at_max = w.epoch() == std::numeric_limits<uint64_t>::max() && !w.epoch_exhausted();
    const gc2::Code c_stale = w.commit(p1.ticket);   // stale: epoch changed
    // now a structural change at max saturates the epoch -> fail closed
    const uint64_t y = w.create(mk(1.0));
    const bool exhausted = w.epoch_exhausted();
    auto p2 = w.begin(req(a, b, 2, 1.0));
    const gc2::Code c_begin = p2.code;
    const gc2::Code c_apply = w.apply(req(a, b, 3, 1.0));
    gc2::Exchange ex; ex.entity = a; ex.seq = 1; ex.energy_J = 10.0;
    const gc2::Code c_ex = w.exchange(ex);
    const bool ok = at_max && c_stale == gc2::Code::stale_epoch && exhausted &&
                    c_begin == gc2::Code::epoch_exhausted && c_apply == gc2::Code::epoch_exhausted &&
                    c_ex == gc2::Code::epoch_exhausted &&
                    w.entity(a)->state.mass_kg == 10.0 && w.entity(a)->revision == 1;
    (void)x; (void)y;
    rec("T07", "epoch saturation: structural change sets epoch_exhausted; begin/apply/exchange fail closed", ok,
        "stale=" + cn(c_stale) + " exhausted=" + std::to_string(exhausted) + " begin=" + cn(c_begin) +
        " apply=" + cn(c_apply) + " exchange=" + cn(c_ex));
}

// T08 replay / payload conflict / seq 0
static void t08() {
    gc2::World w(1, 16);
    const uint64_t a = w.create(mk(10.0)), b = w.create(mk(10.0));
    const gc2::Code c0 = w.apply(req(a, b, 0, 1.0));
    const gc2::Code c1 = w.apply(req(a, b, 5, 2.0));
    const gc2::Code c2 = w.apply(req(a, b, 5, 2.0));            // exact replay
    const gc2::Code c3 = w.apply(req(a, b, 5, 2.0000001));      // same seq, other payload
    const gc2::Code c4 = w.apply(req(a, b, 5, 2.0, 1e-9));      // other payload (charge bit differs)
    const bool ok = c0 == gc2::Code::invalid_seq && c1 == gc2::Code::ok && c2 == gc2::Code::ok &&
                    c3 == gc2::Code::payload_mismatch && c4 == gc2::Code::payload_mismatch &&
                    w.entity(a)->state.mass_kg == 8.0 && w.entity(a)->revision == 2;
    rec("T08", "replay is a no-op, payload conflict refused (bit-exact key), seq 0 refused", ok,
        "seq0=" + cn(c0) + " ok=" + cn(c1) + " replay=" + cn(c2) + " conflict=" + cn(c3));
}

// T09 partial commit impossible
static void t09() {
    // (a) stale commit: neither state, nor revision, nor channel may change
    gc2::World w(1, 16);
    const uint64_t a = w.create(mk(10.0)), b = w.create(mk(10.0));
    w.mark_ledger_baseline();
    auto p = w.begin(req(a, b, 1, 1.0));
    const gc2::Code c_other = w.apply(req(a, b, 2, 1.0));
    const uct::State sa = w.entity(a)->state, sb = w.entity(b)->state;
    const uint64_t ra = w.entity(a)->revision, rb = w.entity(b)->revision;
    const gc2::Channels ch0 = w.channels();
    const gc2::Code c_commit = w.commit(p.ticket);
    const bool no_residue = same_state(w.entity(a)->state, sa) && same_state(w.entity(b)->state, sb) &&
                            w.entity(a)->revision == ra && w.entity(b)->revision == rb &&
                            w.channels().kinetic_J == ch0.kinetic_J &&
                            w.channels().gravity_J == ch0.gravity_J && w.pending_count() == 0;
    // (b) commit that overflows the kinetic channel: state untouched, channel untouched
    gc2::World w2(2, 16);
    uct::Mat3 I; I.m[0][0] = I.m[1][1] = I.m[2][2] = 1.0;
    uct::State S = mk(10.0, {0, 0, 0}, {1e154, 0, 0}, 1000.0); S.inertia_kgm2 = I;
    uct::State D = mk(10.0, {0, 0, 0}, {0, 0, 0}, 1000.0); D.inertia_kgm2 = I;
    const uint64_t c = w2.create(S), d = w2.create(D);
    auto p2 = w2.begin(req(c, d, 1, 1.0));
    const bool prepared = p2.code == gc2::Code::ok;
    w2.channels_for_test().kinetic_J = std::numeric_limits<double>::max();
    const uct::State sc = w2.entity(c)->state, sd = w2.entity(d)->state;
    const gc2::Code c_ovf = w2.commit(p2.ticket);
    const bool overflow_no_residue = prepared && c_ovf == gc2::Code::overflow &&
                                     same_state(w2.entity(c)->state, sc) && same_state(w2.entity(d)->state, sd) &&
                                     w2.entity(c)->revision == 1 && w2.entity(d)->revision == 1 &&
                                     w2.channels().kinetic_J == std::numeric_limits<double>::max();
    const bool ok = c_other == gc2::Code::ok && c_commit == gc2::Code::stale_revision && no_residue &&
                    overflow_no_residue && std::abs(w.ledger_residual()) < 1e-9;
    rec("T09", "partial commit: stale commit and channel-overflow commit leave state/revision/channels intact", ok,
        "stale=" + cn(c_commit) + " no_residue=" + std::to_string(no_residue) + " prepared=" +
        std::to_string(prepared) + " overflow=" + cn(c_ovf) + " ovf_no_residue=" +
        std::to_string(overflow_no_residue));
}

// T10 exception safety / no public Prepared
template <class T, class = void>
struct has_prepared : std::false_type {};
template <class T>
struct has_prepared<T, std::void_t<typename T::Prepared>> : std::true_type {};

static void t10() {
    static_assert(noexcept(std::declval<gc2::World&>().commit(std::declval<const gc2::Ticket&>())),
                  "commit() must be noexcept");
    static_assert(!has_prepared<gc2::World>::value, "World::Prepared must not be public");
    gc2::World w(1, 16);
    const uint64_t a = w.create(mk(10.0)), b = w.create(mk(10.0));
    const size_t pending0 = w.pending_count();
    // a refused begin (mass above the holder) must not leave a pending ticket
    auto br = w.begin(req(a, b, 1, 1000.0));
    const bool refused = br.code == gc2::Code::transfer_exceeds_mass && !br.ticket.valid() &&
                         w.pending_count() == pending0;
    // the refusal is journaled: replay returns the same refusal, state untouched
    const gc2::Code c_rep = w.apply(req(a, b, 1, 1000.0));
    const bool ok = refused && c_rep == gc2::Code::transfer_exceeds_mass &&
                    w.entity(a)->state.mass_kg == 10.0 && w.pending_count() == 0;
    rec("T10", "noexcept commit, no public Prepared, refused begin leaves no pending (refusal journaled)", ok,
        "refused=" + std::to_string(refused) + " replay=" + cn(c_rep) + " pending=" +
        std::to_string(w.pending_count()));
}

// T11 lifecycle
static void t11() {
    gc2::World w(1, 16), w2(2, 16);
    const uint64_t a = w.create(mk(10.0)), b = w.create(mk(10.0));
    auto p1 = w.begin(req(a, b, 1, 1.0));
    w.abort(p1.ticket);
    const gc2::Code c_after_abort = w.commit(p1.ticket);
    auto p2 = w.begin(req(a, b, 1, 1.0));            // same seq after abort is allowed
    const gc2::Code c_ok = w.commit(p2.ticket);
    const gc2::Code c_used = w.commit(p2.ticket);
    const uint64_t x = w2.create(mk(5.0)), y = w2.create(mk(5.0));
    auto p3 = w2.begin(req(x, y, 1, 1.0));
    const gc2::Code c_cross = w.commit(p3.ticket);
    // destroy a live holder with mass, then commit a prepared ticket for it
    const uint64_t z = w.create(mk(4.0));
    auto p4 = w.begin(req(z, b, 1, 1.0));
    w.destroy(z);
    const gc2::Code c_dead = w.commit(p4.ticket);
    // retire refuses a holder with mass
    const uint64_t r = w.create(mk(3.0));
    const gc2::Code c_retire = w.retire(r);
    const bool ok = c_after_abort == gc2::Code::ticket_invalid && c_ok == gc2::Code::ok &&
                    c_used == gc2::Code::ticket_used && c_cross == gc2::Code::ticket_wrong_world &&
                    c_dead == gc2::Code::stale_epoch && c_retire == gc2::Code::retired_nonzero_mass &&
                    w.pending_count() == 0 && w.entity(a)->state.mass_kg == 9.0;
    rec("T11", "lifecycle: abort->invalid, double commit used, cross-world, destroy->stale_epoch, retire mass", ok,
        "abort=" + cn(c_after_abort) + " used=" + cn(c_used) + " cross=" + cn(c_cross) +
        " dead=" + cn(c_dead) + " retire=" + cn(c_retire));
}

// T12 out-of-order and gaps inside the window
static void t12() {
    gc2::World w(1, 16);
    const uint64_t a = w.create(mk(100.0)), b = w.create(mk(100.0));
    const uint64_t seqs[5] = {5, 2, 9, 3, 2};
    gc2::Code c[5];
    for (int i = 0; i < 5; ++i) c[i] = w.apply(req(a, b, seqs[i], 1.0));
    // seq 7 was never used and lies inside (hwm-window, hwm] -> fresh, applied once
    const gc2::Code c7 = w.apply(req(a, b, 7, 1.0));
    const gc2::Code c7r = w.apply(req(a, b, 7, 1.0));
    // hwm = 9, window = 16 -> seq 1 is inside the window and was never used -> fresh
    const gc2::Code c1 = w.apply(req(a, b, 1, 1.0));
    const bool ok = c[0] == gc2::Code::ok && c[1] == gc2::Code::ok && c[2] == gc2::Code::ok &&
                    c[3] == gc2::Code::ok && c[4] == gc2::Code::ok && c7 == gc2::Code::ok &&
                    c7r == gc2::Code::ok && c1 == gc2::Code::ok &&
                    w.entity(a)->state.mass_kg == 94.0;
    rec("T12", "out-of-order: used seqs applied once; unused gaps inside the window are fresh", ok,
        "mass_a=" + d2(w.entity(a)->state.mass_kg) + " seq7_replay=" + cn(c7r));
}

int main(int argc, char** argv) {
    const std::string out = (argc > 1) ? argv[1] : "";
    t01(); t02(); t03(); t04(); t05(); t06(); t07(); t08(); t09(); t10(); t11(); t12();
    std::printf("\nTOTAL %d: PASS %d FAIL %d\n", g_pass + g_fail, g_pass, g_fail);
    if (!out.empty()) {
        std::ofstream f(out);
        f << "{\n \"suite\": \"GRAND-CONVERGENCE-HAIKU-1/tx_tests (01_TRANSACTIONS)\",\n \"pass\": "
          << g_pass << ",\n \"fail\": " << g_fail << ",\n \"tests\": [\n";
        for (size_t i = 0; i < g_rows.size(); ++i)
            f << "  {\"id\": \"" << g_rows[i].id << "\", \"name\": \"" << g_rows[i].name
              << "\", \"verdict\": \"" << g_rows[i].verdict << "\", \"detail\": \"" << g_rows[i].detail
              << "\"}" << (i + 1 < g_rows.size() ? "," : "") << "\n";
        f << " ]\n}\n";
    }
    return g_fail == 0 ? 0 : 1;
}
