// GRAND-CONVERGENCE-HAIKU-1 · TESTS/exchange_tests.cpp
//
// H-F (D14): external exchange of gc2::World — the only way ENERGY crosses the
// world boundary besides destroy() (which is the only way MATTER leaves).
// It writes the six channels that no transaction wrote before (HD-4):
//   heat_in_J, heat_out_J, radiation_J, chemical_J, field_J, work_ext_J.
//
// Sign rule: energy_J > 0 = energy ENTERS the world (holder U grows),
//            energy_J < 0 = energy LEAVES.
// Every channel keeps the sign of Channels::outflow() (CONSERVATION-CONTRACT §3):
//   work_ext_J is work ON the world (+ in)  -> outflow() subtracts it.
// Invariant: closed_energy() + channels().outflow() is unchanged by exchange.
//
// Build:
//   g++ -std=c++20 -O2 -ffp-contract=off -fno-fast-math \
//       -I base/project/Source/Game/AM/Convergence -I SOURCE \
//       TESTS/exchange_tests.cpp -o exchange_tests
// Run: ./exchange_tests out.json
#include "gc2.hpp"

#include <cmath>
#include <cstdio>
#include <fstream>
#include <random>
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

static uct::State mk(double m, uct::Vec3 com = {}, uct::Vec3 P = {}, double U = 1000.0,
                     double q = 0.0) {
    uct::State s;
    s.mass_kg = m; s.com_m = com; s.momentum_kgms = P; s.internal_energy_J = U; s.charge_C = q;
    s.temperature_K = 300.0; s.volume_m3 = 0.01;
    return s;
}
static gc2::Exchange ex(uint64_t id, uint64_t seq, double e, gc2::ExchangeChannel ch) {
    gc2::Exchange x; x.entity = id; x.seq = seq; x.energy_J = e; x.channel = ch; return x;
}
static const char* chn(gc2::ExchangeChannel c) {
    switch (c) {
        case gc2::ExchangeChannel::heat_in:   return "heat_in";
        case gc2::ExchangeChannel::heat_out:  return "heat_out";
        case gc2::ExchangeChannel::radiation: return "radiation";
        case gc2::ExchangeChannel::chemical:  return "chemical";
        case gc2::ExchangeChannel::field:     return "field";
        case gc2::ExchangeChannel::work_ext:  return "work_ext";
    }
    return "?";
}
static double U_of(const gc2::World& w, uint64_t id) { return w.entity(id)->state.internal_energy_J; }
static bool clos(const gc2::World& w) { return std::abs(w.ledger_residual()) < 1e-9; }

// ============================================================ F01 heat_in
static void f01() {
    gc2::World w;
    const uint64_t a = w.create(mk(10.0, {}, {}, 1000.0));
    w.mark_ledger_baseline();
    const gc2::Code c = w.exchange(ex(a, 1, 100.0, gc2::ExchangeChannel::heat_in));
    const bool ok = c == gc2::Code::ok && U_of(w, a) == 1100.0 && w.channels().heat_in_J == 100.0 &&
                    w.entity(a)->revision == 2 && clos(w);
    rec("F01", "heat_in: U 1000 -> 1100, heat_in_J = 100, ledger closed, revision 1 -> 2", ok,
        std::string("apply=") + gc2::code_name(c) + " U=" + d2(U_of(w, a)) +
        " heat_in_J=" + d2(w.channels().heat_in_J) + " residual=" + d2(w.ledger_residual()) +
        " rev=" + std::to_string(w.entity(a)->revision));
}

// ============================================================ F02 heat_out
static void f02() {
    gc2::World w;
    const uint64_t a = w.create(mk(10.0, {}, {}, 1000.0));
    w.mark_ledger_baseline();
    const gc2::Code c = w.exchange(ex(a, 1, -250.0, gc2::ExchangeChannel::heat_out));
    const bool ok = c == gc2::Code::ok && U_of(w, a) == 750.0 && w.channels().heat_out_J == 250.0 &&
                    std::abs(w.channels().outflow() - 250.0) < 1e-12 && clos(w);
    rec("F02", "heat_out (e=-250): U 1000 -> 750, heat_out_J = 250, outflow = +250", ok,
        std::string("apply=") + gc2::code_name(c) + " U=" + d2(U_of(w, a)) +
        " heat_out_J=" + d2(w.channels().heat_out_J) + " outflow=" + d2(w.channels().outflow()));
}

// ============================================================ F03 signed channels
static void f03() {
    gc2::World w;
    const uint64_t a = w.create(mk(10.0, {}, {}, 1000.0));
    w.mark_ledger_baseline();
    gc2::Code c1 = w.exchange(ex(a, 1, 40.0, gc2::ExchangeChannel::radiation));
    gc2::Code c2 = w.exchange(ex(a, 2, -15.0, gc2::ExchangeChannel::radiation));
    gc2::Code c3 = w.exchange(ex(a, 3, 5.0, gc2::ExchangeChannel::chemical));
    gc2::Code c4 = w.exchange(ex(a, 4, -7.0, gc2::ExchangeChannel::field));
    // net e = 40 - 15 + 5 - 7 = 23 -> U = 1023, outflow = -23, sum = 1000
    const bool ok = c1 == gc2::Code::ok && c2 == gc2::Code::ok && c3 == gc2::Code::ok &&
                    c4 == gc2::Code::ok && U_of(w, a) == 1023.0 &&
                    w.channels().radiation_J == 25.0 && w.channels().chemical_J == 5.0 &&
                    w.channels().field_J == -7.0 && std::abs(w.channels().outflow() + 23.0) < 1e-12 &&
                    clos(w);
    rec("F03", "radiation/chemical/field are signed: net +23 -> U 1023, outflow -23, closed+outflow 1000", ok,
        "U=" + d2(U_of(w, a)) + " rad=" + d2(w.channels().radiation_J) +
        " chem=" + d2(w.channels().chemical_J) + " field=" + d2(w.channels().field_J) +
        " outflow=" + d2(w.channels().outflow()) + " residual=" + d2(w.ledger_residual()));
}

// ============================================================ F04 work_ext sign (contract §3)
static void f04() {
    gc2::World w;
    const uint64_t a = w.create(mk(10.0, {}, {}, 1000.0));
    w.mark_ledger_baseline();
    const gc2::Code c1 = w.exchange(ex(a, 1, 300.0, gc2::ExchangeChannel::work_ext));
    const double u1 = U_of(w, a), we1 = w.channels().work_ext_J, out1 = w.channels().outflow();
    const gc2::Code c2 = w.exchange(ex(a, 2, -100.0, gc2::ExchangeChannel::work_ext));
    // work ON the world (+300) enters: U 1300, work_ext_J = 300, outflow = -300
    // work BY the world (-100) leaves: U 1200, work_ext_J = 200, outflow = -200
    const bool ok = c1 == gc2::Code::ok && c2 == gc2::Code::ok && u1 == 1300.0 && we1 == 300.0 &&
                    out1 == -300.0 && U_of(w, a) == 1200.0 && w.channels().work_ext_J == 200.0 &&
                    std::abs(w.channels().outflow() + 200.0) < 1e-12 && clos(w);
    rec("F04", "work_ext per CONSERVATION-CONTRACT §3 (work ON the world, + in): +300 -> U 1300, outflow -300",
        ok, "U=" + d2(U_of(w, a)) + " work_ext_J=" + d2(w.channels().work_ext_J) +
        " outflow=" + d2(w.channels().outflow()) + " residual=" + d2(w.ledger_residual()));
}

// ============================================================ F05 U cannot go negative
static void f05() {
    gc2::World w;
    const uint64_t a = w.create(mk(10.0, {}, {}, 50.0));
    w.mark_ledger_baseline();
    const gc2::Code bad = w.exchange(ex(a, 1, -60.0, gc2::ExchangeChannel::heat_out));
    const bool untouched = U_of(w, a) == 50.0 && w.channels().heat_out_J == 0.0 &&
                           w.entity(a)->revision == 1;
    const gc2::Code good = w.exchange(ex(a, 2, -50.0, gc2::ExchangeChannel::heat_out));
    const bool zero_ok = good == gc2::Code::ok && U_of(w, a) == 0.0 && clos(w);
    const gc2::Code bad2 = w.exchange(ex(a, 3, -1.0, gc2::ExchangeChannel::heat_out));
    const bool ok = bad == gc2::Code::insufficient_internal_energy && untouched && zero_ok &&
                    bad2 == gc2::Code::insufficient_internal_energy;
    rec("F05", "U floor: -60 from U=50 refused (state untouched); -50 -> U=0 ok; then -1 refused", ok,
        std::string("bad=") + gc2::code_name(bad) + " U=" + d2(U_of(w, a)) + " good=" +
        gc2::code_name(good) + " bad2=" + gc2::code_name(bad2) + " residual=" + d2(w.ledger_residual()));
}

// ============================================================ F06 invalid operands
static void f06() {
    gc2::World w;
    const uint64_t a = w.create(mk(10.0));
    const uint64_t d = w.create(mk(2.0));
    w.destroy(d);
    const double out_before = w.channels().outflow();
    const gc2::Code c_zero = w.exchange(ex(a, 1, 0.0, gc2::ExchangeChannel::heat_in));
    const gc2::Code c_nan = w.exchange(ex(a, 2, std::nan(""), gc2::ExchangeChannel::heat_in));
    const gc2::Code c_inf = w.exchange(ex(a, 3, std::numeric_limits<double>::infinity(), gc2::ExchangeChannel::heat_in));
    gc2::Exchange x = ex(a, 4, 1.0, gc2::ExchangeChannel::heat_in); x.entity = 999999;
    const gc2::Code c_unknown = w.exchange(x);
    const gc2::Code c_dead = w.exchange(ex(d, 5, 1.0, gc2::ExchangeChannel::heat_in));
    const bool ok = c_zero == gc2::Code::refused_atomic && c_nan == gc2::Code::nonfinite &&
                    c_inf == gc2::Code::nonfinite && c_unknown == gc2::Code::unknown_owner &&
                    c_dead == gc2::Code::owner_dead && U_of(w, a) == 1000.0 &&
                    w.entity(a)->revision == 1 && w.channels().outflow() == out_before;
    rec("F06", "invalid exchange refused and not booked: zero/NaN/Inf/unknown/dead", ok,
        std::string("zero=") + gc2::code_name(c_zero) + " nan=" + gc2::code_name(c_nan) +
        " inf=" + gc2::code_name(c_inf) + " unknown=" + gc2::code_name(c_unknown) +
        " dead=" + gc2::code_name(c_dead) + " U=" + d2(U_of(w, a)));
}

// ============================================================ F07 idempotency journal
static void f07() {
    gc2::World w(0, 4);                                  // window W = 4
    const uint64_t a = w.create(mk(10.0, {}, {}, 1000.0));
    w.mark_ledger_baseline();
    const gc2::Code c1 = w.exchange(ex(a, 1, 100.0, gc2::ExchangeChannel::heat_in));
    const gc2::Code again = w.exchange(ex(a, 1, 100.0, gc2::ExchangeChannel::heat_in));
    const bool replay_ok = again == gc2::Code::ok && U_of(w, a) == 1100.0 &&
                           w.entity(a)->revision == 2 && w.channels().heat_in_J == 100.0;
    const gc2::Code conflict = w.exchange(ex(a, 1, 101.0, gc2::ExchangeChannel::heat_in));
    const gc2::Code seq0 = w.exchange(ex(a, 0, 1.0, gc2::ExchangeChannel::heat_in));
    // a refusal on a fresh seq is stored: replay returns the same code
    const gc2::Code ref1 = w.exchange(ex(a, 2, -1.0e9, gc2::ExchangeChannel::heat_out));
    const gc2::Code ref2 = w.exchange(ex(a, 2, -1.0e9, gc2::ExchangeChannel::heat_out));
    // push hwm: seq 3,4,5,6 -> after seq 6, seq <= 6-4=2 is out of window
    for (uint64_t sq = 3; sq <= 6; ++sq) w.exchange(ex(a, sq, 1.0, gc2::ExchangeChannel::heat_in));
    const gc2::Code old1 = w.exchange(ex(a, 1, 100.0, gc2::ExchangeChannel::heat_in));
    const double u_after = U_of(w, a);
    const bool ok = c1 == gc2::Code::ok && replay_ok && conflict == gc2::Code::payload_mismatch &&
                    seq0 == gc2::Code::invalid_seq &&
                    ref1 == gc2::Code::insufficient_internal_energy &&
                    ref2 == gc2::Code::insufficient_internal_energy &&
                    old1 == gc2::Code::too_old && u_after == 1104.0 && clos(w);
    rec("F07", "exchange journal: replay ok (no double add), payload conflict, seq=0, refused seq stored, too_old",
        ok, std::string("replay=") + gc2::code_name(again) + " conflict=" + gc2::code_name(conflict) +
        " seq0=" + gc2::code_name(seq0) + " refused replay=" + gc2::code_name(ref2) +
        " evicted=" + gc2::code_name(old1) + " U=" + d2(u_after));
}

// ============================================================ F08 expect_* checks & revision
static void f08() {
    gc2::World w;
    const uint64_t a = w.create(mk(10.0, {}, {}, 1000.0));
    gc2::Exchange x = ex(a, 1, 10.0, gc2::ExchangeChannel::heat_in); x.expect_revision = 1;
    const gc2::Code c1 = w.exchange(x);
    const uint64_t rev_after = w.entity(a)->revision;
    gc2::Exchange x2 = ex(a, 2, 10.0, gc2::ExchangeChannel::heat_in); x2.expect_revision = 1;   // stale
    const gc2::Code c2 = w.exchange(x2);
    gc2::Exchange x3 = ex(a, 3, 10.0, gc2::ExchangeChannel::heat_in); x3.expect_revision = 2;
    const gc2::Code c3 = w.exchange(x3);
    gc2::Exchange x4 = ex(a, 4, 10.0, gc2::ExchangeChannel::heat_in); x4.expect_generation = 12345;
    const gc2::Code c4 = w.exchange(x4);
    gc2::Exchange x5 = ex(a, 5, 10.0, gc2::ExchangeChannel::heat_in); x5.expect_epoch = w.epoch() + 7;
    const gc2::Code c5 = w.exchange(x5);
    const bool ok = c1 == gc2::Code::ok && rev_after == 2 && c2 == gc2::Code::stale_revision &&
                    c3 == gc2::Code::ok && c4 == gc2::Code::stale_generation &&
                    c5 == gc2::Code::stale_epoch && w.entity(a)->revision == 3 && U_of(w, a) == 1020.0;
    rec("F08", "expect_revision / expect_generation / expect_epoch; every committed exchange bumps revision",
        ok, std::string("c1=") + gc2::code_name(c1) + " stale_rev=" + gc2::code_name(c2) +
        " c3=" + gc2::code_name(c3) + " stale_gen=" + gc2::code_name(c4) +
        " stale_epoch=" + gc2::code_name(c5) + " rev=" + std::to_string(w.entity(a)->revision) +
        " U=" + d2(U_of(w, a)));
}

// ============================================================ F09 generation / dead entity
static void f09() {
    gc2::World w;
    const uint64_t a = w.create(mk(10.0, {}, {}, 1000.0));
    const uint64_t gen_a = w.entity(a)->generation;
    const gc2::Code c1 = w.exchange(ex(a, 1, 5.0, gc2::ExchangeChannel::heat_in));
    w.destroy(a);
    const gc2::Code dead = w.exchange(ex(a, 2, 5.0, gc2::ExchangeChannel::heat_in));
    const uint64_t b = w.create(mk(10.0, {}, {}, 1000.0));
    const uint64_t gen_b = w.entity(b)->generation;
    gc2::Exchange x = ex(b, 1, 5.0, gc2::ExchangeChannel::heat_in); x.expect_generation = gen_a;
    const gc2::Code old_gen = w.exchange(x);                          // new holder: expect_gen is stale
    gc2::Exchange x2 = ex(b, 2, 5.0, gc2::ExchangeChannel::heat_in); x2.expect_generation = gen_b;
    const gc2::Code fresh_seq = w.exchange(x2);                       // fresh seq for the new holder
    gc2::Exchange x3 = ex(b, 1, 5.0, gc2::ExchangeChannel::heat_in); x3.expect_generation = gen_b;
    const gc2::Code same_seq_other_payload = w.exchange(x3);          // seq 1 was stored with gen_a -> conflict
    const bool ok = c1 == gc2::Code::ok && dead == gc2::Code::owner_dead && gen_b != gen_a &&
                    old_gen == gc2::Code::stale_generation && fresh_seq == gc2::Code::ok &&
                    same_seq_other_payload == gc2::Code::payload_mismatch && U_of(w, b) == 1005.0;
    rec("F09", "dead holder -> owner_dead; a new generation has its own seq space and generation check", ok,
        std::string("dead=") + gc2::code_name(dead) + " old_gen=" + gc2::code_name(old_gen) +
        " fresh_seq=" + gc2::code_name(fresh_seq) + " seq1_other_payload=" +
        gc2::code_name(same_seq_other_payload) + " U_b=" + d2(U_of(w, b)));
}

// ============================================================ F10 channel overflow
static void f10() {
    gc2::World w;
    const uint64_t a = w.create(mk(10.0, {}, {}, 1000.0));
    w.channels_for_test().heat_in_J = 1.7e308;                  // 1.7e308 + 1.7e308 = inf in double
    const gc2::Code c = w.exchange(ex(a, 1, 1.7e308, gc2::ExchangeChannel::heat_in));
    const bool ok = c == gc2::Code::overflow && U_of(w, a) == 1000.0 &&
                    w.entity(a)->revision == 1 && w.channels().heat_in_J == 1.7e308;
    rec("F10", "channel overflow refused, state and channel untouched", ok,
        std::string("apply=") + gc2::code_name(c) + " U=" + d2(U_of(w, a)));
}

// ============================================================ F11 U overflow
static void f11() {
    gc2::World w;
    const uint64_t a = w.create(mk(10.0, {}, {}, 1.7e308));
    const gc2::Code c = w.exchange(ex(a, 1, 1.7e308, gc2::ExchangeChannel::heat_in));
    const bool ok = c == gc2::Code::overflow && U_of(w, a) == 1.7e308 &&
                    w.entity(a)->revision == 1;
    rec("F11", "U overflow (1.7e308 + 1.7e308) refused, state untouched", ok,
        std::string("apply=") + gc2::code_name(c) + " U=" + d2(U_of(w, a)));
}

// ============================================================ F12 ledger over a mixed sequence
static void f12() {
    gc2::World w;
    const uint64_t a = w.create(mk(10.0, {}, {}, 1000.0));
    const uint64_t b = w.create(mk(10.0, {}, {}, 500.0));
    w.mark_ledger_baseline();
    const double E0 = w.closed_energy();
    double sum = 0.0;
    struct Op { uint64_t id; double e; gc2::ExchangeChannel ch; } ops[] = {
        {a, 100.0, gc2::ExchangeChannel::heat_in},   {a, -30.0, gc2::ExchangeChannel::radiation},
        {a, 40.0, gc2::ExchangeChannel::work_ext},  {b, 25.0, gc2::ExchangeChannel::chemical},
        {b, -10.0, gc2::ExchangeChannel::field},    {b, -60.0, gc2::ExchangeChannel::heat_out},
        {a, -20.0, gc2::ExchangeChannel::heat_out}, {a, 15.0, gc2::ExchangeChannel::field},
    };
    uint64_t seq = 0;
    bool all_ok = true;
    for (const auto& o : ops) {
        ++seq;
        if (w.exchange(ex(o.id, seq, o.e, o.ch)) != gc2::Code::ok) all_ok = false;
        sum += o.e;
    }
    const double dE = w.closed_energy() - E0;
    const double out = w.channels().outflow();
    const bool ok = all_ok && std::abs(dE - sum) < 1e-9 && std::abs(out + sum) < 1e-9 && clos(w) &&
                    std::abs(w.channels().heat_in_J - 100.0) < 1e-12 &&
                    std::abs(w.channels().heat_out_J - 80.0) < 1e-12 &&
                    std::abs(w.channels().radiation_J + 30.0) < 1e-12 &&
                    std::abs(w.channels().chemical_J - 25.0) < 1e-12 &&
                    std::abs(w.channels().field_J - 5.0) < 1e-12 &&
                    std::abs(w.channels().work_ext_J - 40.0) < 1e-12;
    rec("F12", "mixed sequence over 6 channels: dClosed = sum(e) = 45, outflow = -45, ledger closed", ok,
        "dE=" + d2(dE) + " outflow=" + d2(out) + " residual=" + d2(w.ledger_residual()) +
        " heat_in=" + d2(w.channels().heat_in_J) + " heat_out=" + d2(w.channels().heat_out_J) +
        " rad=" + d2(w.channels().radiation_J) + " chem=" + d2(w.channels().chemical_J) +
        " field=" + d2(w.channels().field_J) + " work=" + d2(w.channels().work_ext_J));
}

// ============================================================ F13 property: 50k random exchanges
static void f13() {
    gc2::World w(0, 200000);
    const uint64_t a = w.create(mk(10.0, {}, {}, 1.0e6));
    w.mark_ledger_baseline();
    std::mt19937_64 rng(0xC0FFEEULL);
    std::uniform_real_distribution<double> u01(0.0, 1.0);
    long double u_or = 1.0e6L, sum_or = 0.0L;
    int okc = 0, refused = 0, bad = 0;
    for (uint64_t i = 1; i <= 50000 && bad == 0; ++i) {
        const int ch = static_cast<int>(rng() % 6);
        const double e = (u01(rng) * 2.0 - 1.0) * 500.0;
        const gc2::Code c = w.exchange(ex(a, i, e, static_cast<gc2::ExchangeChannel>(ch)));
        const double U = U_of(w, a);
        if (c == gc2::Code::ok) { ++okc; u_or += e; sum_or += e; }
        else if (c == gc2::Code::insufficient_internal_energy) { ++refused; }
        else { ++bad; break; }
        const double relU = std::abs(static_cast<double>(u_or - static_cast<long double>(U))) /
                            std::max(1.0, std::abs(static_cast<double>(u_or)));
        if (relU > 1e-9) ++bad;
        const double out = w.channels().outflow();
        const double relO = std::abs(static_cast<double>(-sum_or - static_cast<long double>(out))) /
                            std::max(1.0, std::abs(static_cast<double>(sum_or)));
        if (relO > 1e-9) ++bad;
    }
    const double scale = std::max(1.0, std::abs(w.closed_energy()) + std::abs(w.channels().outflow()));
    const bool ok = bad == 0 && std::abs(w.ledger_residual()) < 1e-9 * scale;
    rec("F13", "50k random exchanges (6 channels, both signs): U and outflow match a long-double oracle; ledger closed",
        ok, "ok=" + std::to_string(okc) + " refused=" + std::to_string(refused) + " bad=" +
        std::to_string(bad) + " residual=" + d2(w.ledger_residual()) + " scale=" + d2(scale));
}

// ============================================================ F14 all six channels are writable
static void f14() {
    gc2::World w;
    const uint64_t a = w.create(mk(10.0, {}, {}, 1000.0));
    w.mark_ledger_baseline();
    const gc2::ExchangeChannel chs[6] = {gc2::ExchangeChannel::heat_in, gc2::ExchangeChannel::heat_out,
                                         gc2::ExchangeChannel::radiation, gc2::ExchangeChannel::chemical,
                                         gc2::ExchangeChannel::field, gc2::ExchangeChannel::work_ext};
    bool all_ok = true;
    double sum = 0.0;
    for (int i = 0; i < 6; ++i) {
        const double e = static_cast<double>(i + 1);            // +1 .. +6
        if (w.exchange(ex(a, static_cast<uint64_t>(i + 1), e, chs[i])) != gc2::Code::ok) all_ok = false;
        sum += e;
    }
    const gc2::Channels& c = w.channels();
    const bool nz = c.heat_in_J != 0.0 && c.heat_out_J != 0.0 && c.radiation_J != 0.0 &&
                    c.chemical_J != 0.0 && c.field_J != 0.0 && c.work_ext_J != 0.0;
    // sum = 21 -> U 1021, outflow = -21 (heat_out got +2 into heat_out_J with e=+2: 2)
    const bool ok = all_ok && nz && U_of(w, a) == 1021.0 &&
                    std::abs(c.outflow() + sum) < 1e-12 && clos(w);
    rec("F14", "all six boundary channels written by exchange (HD-4 closed): heat_in/heat_out/radiation/chemical/field/work_ext",
        ok, "heat_in=" + d2(c.heat_in_J) + " heat_out=" + d2(c.heat_out_J) + " rad=" + d2(c.radiation_J) +
        " chem=" + d2(c.chemical_J) + " field=" + d2(c.field_J) + " work=" + d2(c.work_ext_J) +
        " U=" + d2(U_of(w, a)) + " outflow=" + d2(c.outflow()));
}

// ============================================================ F15 exchange + transfer
static void f15() {
    gc2::World w;
    const uint64_t a = w.create(mk(10.0, {}, {}, 1000.0));
    const uint64_t b = w.create(mk(10.0, {}, {}, 1000.0));
    w.mark_ledger_baseline();
    w.exchange(ex(a, 1, 100.0, gc2::ExchangeChannel::heat_in));
    gc2::Request r; r.src = a; r.dst = b; r.seq = 1; r.mass_kg = 2.0; r.internal_energy_J = 100.0;
    const gc2::Code c = w.apply(r);
    const bool ok = c == gc2::Code::ok && U_of(w, a) == 1000.0 && U_of(w, b) == 1100.0 &&
                    w.channels().heat_in_J == 100.0 && w.channels().kinetic_J == 0.0 && clos(w);
    rec("F15", "exchange then transfer: channels are not disturbed by a transfer; ledger closed", ok,
        std::string("apply=") + gc2::code_name(c) + " Ua=" + d2(U_of(w, a)) + " Ub=" + d2(U_of(w, b)) +
        " heat_in_J=" + d2(w.channels().heat_in_J) + " residual=" + d2(w.ledger_residual()));
}

// ============================================================ F16 exchange then destroy
static void f16() {
    gc2::World w;
    const uint64_t a = w.create(mk(10.0, {0, 0, 2.0}, {}, 1000.0));
    w.set_gravity(true, 9.80665);
    w.mark_ledger_baseline();
    w.exchange(ex(a, 1, 50.0, gc2::ExchangeChannel::heat_in));
    const gc2::Code d = w.destroy(a);
    const bool ok = d == gc2::Code::ok && w.channels().destroyed_mass_kg == 10.0 &&
                    std::abs(w.channels().destroyed_energy_J - (1050.0 + 10.0 * 9.80665 * 2.0)) < 1e-9 &&
                    std::abs(w.channels().gravity_J - 10.0 * 9.80665 * 2.0) < 1e-9 && clos(w);
    rec("F16", "exchange then destroy: U=1050 booked to destruction_J, PE to gravity_J, mass 10 to destroyed_mass_kg", ok,
        std::string("destroy=") + gc2::code_name(d) + " destroyed_energy_J=" + d2(w.channels().destroyed_energy_J) +
        " gravity_J=" + d2(w.channels().gravity_J) + " residual=" + d2(w.ledger_residual()));
}

// ============================================================ F17 refusal is stored
static void f17() {
    gc2::World w;
    const uint64_t a = w.create(mk(10.0, {}, {}, 10.0));
    const gc2::Code r1 = w.exchange(ex(a, 1, -100.0, gc2::ExchangeChannel::heat_out));   // refused: U = 10
    const gc2::Code top = w.exchange(ex(a, 2, 1000.0, gc2::ExchangeChannel::heat_in));  // U = 1010
    const gc2::Code r2 = w.exchange(ex(a, 1, -100.0, gc2::ExchangeChannel::heat_out));  // replay of the refusal
    const bool ok = r1 == gc2::Code::insufficient_internal_energy && top == gc2::Code::ok &&
                    r2 == gc2::Code::insufficient_internal_energy && U_of(w, a) == 1010.0;
    rec("F17", "a refusal on a fresh seq is stored: replay returns the same refusal even after the state changed", ok,
        std::string("first=") + gc2::code_name(r1) + " topup=" + gc2::code_name(top) +
        " replay=" + gc2::code_name(r2) + " U=" + d2(U_of(w, a)));
}

// ============================================================ F18 journal round-trip
static void f18() {
    gc2::World w(0, 8);
    const uint64_t a = w.create(mk(10.0, {}, {}, 1000.0));
    w.exchange(ex(a, 1, 50.0, gc2::ExchangeChannel::heat_in));          // U = 1050
    const std::string blob = w.exchange_idem().serialize();
    gc2::World w2(0, 8);
    const uint64_t b = w2.create(mk(10.0, {}, {}, 1000.0));
    std::string err;
    const bool parsed = w2.exchange_idem_mut().deserialize(blob, err);
    const gc2::Code rep = w2.exchange(ex(b, 1, 50.0, gc2::ExchangeChannel::heat_in));  // replay after restore
    const bool replay_ok = rep == gc2::Code::ok && U_of(w2, b) == 1000.0;             // NOT applied again
    std::string err2;
    const bool corrupt = !w2.exchange_idem_mut().deserialize(blob + "x", err2);
    const bool ok = parsed && err.empty() && replay_ok && corrupt;
    rec("F18", "exchange journal: serialize -> deserialize restores the seq window (replay, not re-applied); corrupt blob refused",
        ok, std::string("parsed=") + std::to_string(parsed) + " replay=" + gc2::code_name(rep) +
        " U=" + d2(U_of(w2, b)) + " corrupt_refused=" + std::to_string(corrupt) + " err=" + err2);
}

int main(int argc, char** argv) {
    const std::string out = (argc > 1) ? argv[1] : "";
    f01(); f02(); f03(); f04(); f05(); f06(); f07(); f08(); f09(); f10();
    f11(); f12(); f13(); f14(); f15(); f16(); f17(); f18();
    std::printf("\nTOTAL %d: PASS %d FAIL %d\n", g_pass + g_fail, g_pass, g_fail);
    if (!out.empty()) {
        std::ofstream f(out);
        f << "{\n \"suite\": \"GRAND-CONVERGENCE-HAIKU-1/exchange_tests\",\n \"pass\": " << g_pass
          << ",\n \"fail\": " << g_fail << ",\n \"tests\": [\n";
        for (size_t i = 0; i < g_rows.size(); ++i) {
            f << "  {\"id\": \"" << g_rows[i].id << "\", \"name\": \"" << g_rows[i].name
              << "\", \"verdict\": \"" << g_rows[i].verdict << "\", \"detail\": \"" << g_rows[i].detail << "\"}"
              << (i + 1 < g_rows.size() ? "," : "") << "\n";
        }
        f << " ]\n}\n";
    }
    return g_fail == 0 ? 0 : 1;
}
