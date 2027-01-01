// GRAND-CONVERGENCE-HAIKU-1 · TESTS/gc2_tests.cpp
//
// H03 counterexamples (each one is RED on Opus-1 gc_core.hpp and GREEN on gc2.hpp),
// H04 bounded idempotency semantics, H05 property tests.
//
// Build:
//   g++ -std=c++20 -O2 -ffp-contract=off -fno-fast-math
//       -I base/project/Source/Game/AM/Convergence -I pkg/.../SOURCE \
//       TESTS/gc2_tests.cpp -o gc2_tests
// Run:  ./gc2_tests out.json
#include "gc2.hpp"
#include "gc_core_ref.hpp"   // Opus-1 layer, unchanged, only for RED demonstrations

#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <limits>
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
                     double q = 0.0, uct::Vec3 L = {}, uct::Mat3 I = {}) {
    uct::State s;
    s.mass_kg = m; s.com_m = com; s.momentum_kgms = P; s.internal_energy_J = U; s.charge_C = q;
    s.angular_momentum_kgm2s = L; s.inertia_kgm2 = I;
    s.temperature_K = 300.0; s.volume_m3 = 0.01;
    return s;
}

static bool near(double a, double b, double rel) {
    const double s = std::max({1.0, std::abs(a), std::abs(b)});
    return std::abs(a - b) <= rel * s;
}

// ============================================================ A01 self transfer
static void a01() {
    // RED: Opus-1 gc_core lets src==dst through and overwrites one entity with both results.
    gc::World w1;
    uct::State s = mk(10.0);
    const uint64_t id = w1.create(s);
    gc::Request r; r.src = id; r.dst = id; r.seq = 1; r.mass_kg = 2.0;
    const gc::Prepared p = w1.prepare(r);
    const gc::Code c = w1.commit(p);
    const double m_after = w1.entities[id].state.mass_kg;
    const bool red = (c == gc::Code::ok) && (m_after != 10.0);
    rec("A01", "self-transfer: Opus-1 gc_core creates mass (RED)", red,
        "gc_core commit=" + std::string(gc::code_name(c)) + " mass 10 -> " + d2(m_after));

    gc2::World w;
    const uint64_t a = w.create(s);
    w.mark_ledger_baseline();
    gc2::Request r2; r2.src = a; r2.dst = a; r2.seq = 1; r2.mass_kg = 2.0;
    const gc2::Code c2 = w.apply(r2);
    const double m2 = w.entity(a)->state.mass_kg;
    rec("A01", "self-transfer: gc2 refuses, mass unchanged", c2 == gc2::Code::self_transfer && m2 == 10.0,
        std::string("apply=") + gc2::code_name(c2) + " mass=" + d2(m2) + " residual=" + d2(w.ledger_residual()));
}

// ============================================================ A02 momentum / KE / channels
static void a02() {
    // src: 2 kg at +3 m/s (P=+6), dst: 3 kg at -1 m/s (P=-3). Transfer 1 kg, no charge, no U.
    uct::Mat3 Is, Id;
    Is.m[0][0] = Is.m[1][1] = Is.m[2][2] = 0.5;
    Id.m[0][0] = Id.m[1][1] = Id.m[2][2] = 1.0;
    const uct::State S = mk(2.0, {0, 0, 0}, {6, 0, 0}, 1000.0, 0.0, {0, 0, 4}, Is);
    const uct::State D = mk(3.0, {1, 0, 0}, {-3, 0, 0}, 500.0, 0.0, {0, 0, -1}, Id);

    // RED: Opus-1 gc_core moves mass only; momentum is left behind and KE is not booked anywhere.
    gc::World w1;
    const uint64_t a1 = w1.create(S), b1 = w1.create(D);
    gc::Request r; r.src = a1; r.dst = b1; r.seq = 1; r.mass_kg = 1.0;
    const gc::Code c1 = w1.apply(r);
    // recompute the initial energy from the input states with an independent oracle
    const long double ke_s0 = (long double)6 * 6 / (2 * 2), ke_d0 = (long double)3 * 3 / (2 * 3);
    const long double ke_s1 = std::pow((long double)w1.entities[a1].state.momentum_kgms.x, 2) /
                             (2 * (long double)w1.entities[a1].state.mass_kg);
    const long double ke_d1 = std::pow((long double)w1.entities[b1].state.momentum_kgms.x, 2) /
                             (2 * (long double)w1.entities[b1].state.mass_kg);
    const long double dKE = (ke_s0 + ke_d0) - (ke_s1 + ke_d1);
    const bool red = (c1 == gc::Code::ok) && std::abs((double)dKE) > 1.0 &&
                     std::abs(w1.channels.net_in()) == 0.0;
    rec("A02", "moving bodies: Opus-1 gc_core leaves KE defect unbooked (RED)", red,
        "dKE=" + d2((double)dKE) + " J, channels.net_in=" + d2(w1.channels.net_in()) + " J");

    // GREEN: gc2 carries specific momentum/angular momentum and books the defect to kinetic_J.
    gc2::World w;
    const uint64_t a = w.create(S), b = w.create(D);
    w.mark_ledger_baseline();
    const double E0 = w.closed_energy();
    gc2::Request r2; r2.src = a; r2.dst = b; r2.seq = 1; r2.mass_kg = 1.0;
    const gc2::Code c2 = w.apply(r2);
    const uct::State& A = w.entity(a)->state; const uct::State& B = w.entity(b)->state;
    const long double P_tot = (long double)A.momentum_kgms.x + B.momentum_kgms.x;
    const long double L_tot = (long double)A.angular_momentum_kgm2s.z + B.angular_momentum_kgm2s.z;
    const double dke_ch = w.channels().kinetic_J;
    const double resid = w.ledger_residual();
    const long double mu = (long double)1.0 * 3.0 / 4.0;
    const long double dx = -0.75L;   // cs - cd_new
    const long double Iyy_expect = 1.0L + 0.5L * 0.5L + mu * dx * dx;
    // independent analytic oracle: orbital + spin KE of both bodies before and after
    const long double Ia = 0.5L * 0.5L;                       // (1-f) * I_src, z axis
    const long double Ib = 1.0L + 0.5L * 0.5L + mu * dx * dx;
    const long double KE_before = 0.5L * 6 * 6 / 2 + 0.5L * 4 * 4 / 0.5L + 0.5L * 3 * 3 / 3 + 0.5L * 1 * 1 / 1.0L;
    const long double KE_after = 0.5L * 3 * 3 / 1 + 0.5L * 2 * 2 / Ia + 0.5L * 0 * 0 / 4 + 0.5L * 1 * 1 / Ib;
    const long double dke_expect = KE_before - KE_after;
    const bool ok = c2 == gc2::Code::ok && near((double)P_tot, 3.0, 1e-12) &&
                    near((double)L_tot, 3.0, 1e-12) && near(A.mass_kg, 1.0, 0) && near(B.mass_kg, 4.0, 0) &&
                    near(A.momentum_kgms.x, 3.0, 1e-12) && near(B.momentum_kgms.x, 0.0, 1e-12) &&
                    near(dke_ch, (double)dke_expect, 1e-12) && std::abs(resid) < 1e-9 * std::max(1.0, E0) &&
                    near(B.com_m.x, 0.75, 1e-12) && near(B.inertia_kgm2.m[1][1], (double)Iyy_expect, 1e-12) &&
                    near(B.inertia_kgm2.m[0][0], 1.0 + 0.5 * 0.5, 1e-12);
    rec("A02", "moving bodies: gc2 conserves P,L, books KE to channel, parallel-axis inertia", ok,
        "P=" + d2((double)P_tot) + " L=" + d2((double)L_tot) + " dKE->channel=" + d2(dke_ch) +
        " oracle_dKE=" + d2((double)dke_expect) + " ledger_residual=" + d2(resid) +
        " Iyy=" + d2(B.inertia_kgm2.m[1][1]) + " expect=" + d2((double)Iyy_expect));
}

// ============================================================ A03 revision wrap
static void a03() {
    gc::World w1;
    const uint64_t a1 = w1.create(mk(10.0)), b1 = w1.create(mk(10.0));
    w1.entities[a1].revision = std::numeric_limits<uint64_t>::max();
    gc::Request r; r.src = a1; r.dst = b1; r.seq = 1; r.mass_kg = 1.0;
    const gc::Code c1 = w1.apply(r);
    const uint64_t rev_after = w1.entities[a1].revision;
    const bool red = (c1 == gc::Code::ok) && rev_after == 0;
    rec("A03", "revision UINT64_MAX: Opus-1 gc_core wraps to 0 (RED)", red,
        "apply=" + std::string(gc::code_name(c1)) + " revision_after=" + std::to_string(rev_after));

    gc2::World w;
    const uint64_t a = w.create(mk(10.0)), b = w.create(mk(10.0));
    w.force_revision_for_test(a, std::numeric_limits<uint64_t>::max());
    gc2::Request r2; r2.src = a; r2.dst = b; r2.seq = 1; r2.mass_kg = 1.0;
    const gc2::Code c2 = w.apply(r2);
    rec("A03", "revision UINT64_MAX: gc2 fails closed", c2 == gc2::Code::revision_exhausted &&
        w.entity(a)->state.mass_kg == 10.0 && w.entity(a)->revision == std::numeric_limits<uint64_t>::max(),
        std::string("apply=") + gc2::code_name(c2));
}

// ============================================================ A04 epoch / generation binding
static void a04() {
    gc2::World w;
    const uint64_t a = w.create(mk(10.0)), b = w.create(mk(10.0));
    gc2::Request r; r.src = a; r.dst = b; r.seq = 1; r.mass_kg = 1.0;
    auto pr = w.begin(r);
    const uint64_t c = w.create(mk(1.0));   // any structural change bumps the epoch
    (void)c;
    const gc2::Code cc = w.commit(pr.ticket);
    const bool ok1 = pr.code == gc2::Code::ok && cc == gc2::Code::stale_epoch &&
                     w.entity(a)->state.mass_kg == 10.0 && w.entity(b)->state.mass_kg == 10.0;
    rec("A04", "prepare -> structural change -> commit: stale_epoch, no state change", ok1,
        std::string("commit=") + gc2::code_name(cc));

    // retire + recreate the destination between prepare and commit
    gc2::World w2;
    const uint64_t a2 = w2.create(mk(10.0)), b2 = w2.create(mk(10.0));
    gc2::Request q; q.src = a2; q.dst = b2; q.seq = 1; q.mass_kg = 1.0;
    auto pr2 = w2.begin(q);
    w2.destroy(b2);
    const uint64_t b2n = w2.create(mk(10.0));
    (void)b2n;
    const gc2::Code cc2 = w2.commit(pr2.ticket);
    const bool ok2 = cc2 == gc2::Code::stale_epoch && w2.entity(a2)->state.mass_kg == 10.0;
    rec("A04", "prepare -> destroy/recreate dst -> commit refused", ok2,
        std::string("commit=") + gc2::code_name(cc2));

    // generation differs while the epoch is unchanged (test hook): commit must
    // still refuse - the epoch is not the only guard
    gc2::World w4;
    const uint64_t a4 = w4.create(mk(10.0)), b4 = w4.create(mk(10.0));
    gc2::Request q4; q4.src = a4; q4.dst = b4; q4.seq = 1; q4.mass_kg = 1.0;
    auto pr4 = w4.begin(q4);
    w4.force_generation_for_test(b4, w4.entity(b4)->generation + 100);
    const gc2::Code cc4 = w4.commit(pr4.ticket);
    rec("A04", "generation changed, epoch unchanged -> stale_generation", cc4 == gc2::Code::stale_generation,
        std::string("commit=") + gc2::code_name(cc4));

    // explicit generation check
    gc2::World w3;
    const uint64_t a3 = w3.create(mk(10.0)), b3 = w3.create(mk(10.0));
    gc2::Request q3; q3.src = a3; q3.dst = b3; q3.seq = 1; q3.mass_kg = 1.0;
    q3.expect_gen_dst = w3.entity(b3)->generation + 7;
    const gc2::Code cc3 = w3.apply(q3);
    rec("A04", "expect_gen_dst mismatch -> stale_generation", cc3 == gc2::Code::stale_generation,
        std::string("apply=") + gc2::code_name(cc3));
}

// ============================================================ A05 one path, idempotent replay
static void a05() {
    gc2::World w;
    const uint64_t a = w.create(mk(10.0)), b = w.create(mk(10.0));
    w.mark_ledger_baseline();
    gc2::Request r; r.src = a; r.dst = b; r.seq = 7; r.mass_kg = 2.0;
    const gc2::Code c1 = w.apply(r);
    const gc2::Code c2 = w.apply(r);                 // replay: no second transfer
    gc2::Request r2 = r; r2.mass_kg = 3.0;           // same key, other payload
    const gc2::Code c3 = w.apply(r2);
    // direct prepare+commit then apply of the same request -> replay of the recorded outcome
    gc2::Request r3; r3.src = a; r3.dst = b; r3.seq = 8; r3.mass_kg = 1.0;
    auto pr = w.begin(r3);
    const gc2::Code c4 = w.commit(pr.ticket);
    const gc2::Code c5 = w.apply(r3);
    const bool ok = c1 == gc2::Code::ok && c2 == gc2::Code::ok && c3 == gc2::Code::payload_mismatch &&
                    c4 == gc2::Code::ok && c5 == gc2::Code::ok &&
                    near(w.entity(a)->state.mass_kg, 7.0, 0) && near(w.entity(b)->state.mass_kg, 13.0, 0) &&
                    w.entity(a)->revision == 3 && std::abs(w.ledger_residual()) < 1e-9;
    rec("A05", "apply replay / payload conflict / begin+commit recorded in the same journal", ok,
        "replay=" + std::string(gc2::code_name(c2)) + " conflict=" + gc2::code_name(c3) +
        " mass_a=" + d2(w.entity(a)->state.mass_kg) + " rev_a=" + std::to_string(w.entity(a)->revision));
}

// ============================================================ A06 forged prepared state
static void a06() {
    // RED: Opus-1 Prepared is a public struct; a caller can commit arbitrary states.
    gc::World w1;
    const uint64_t a1 = w1.create(mk(10.0)), b1 = w1.create(mk(10.0));
    gc::Prepared p;
    p.valid = true; p.code = gc::Code::ok; p.src = a1; p.dst = b1;
    p.a = mk(1e9); p.b = mk(1e9);
    p.rev_a = w1.entities[a1].revision + 1; p.rev_b = w1.entities[b1].revision + 1;
    const gc::Code c1 = w1.commit(p);
    const double created = w1.entities[a1].state.mass_kg + w1.entities[b1].state.mass_kg - 20.0;
    const bool red = (c1 == gc::Code::ok) && created > 1e8;
    rec("A06", "forged Prepared: Opus-1 gc_core accepts arbitrary state (RED)", red,
        "commit=" + std::string(gc::code_name(c1)) + " mass created=" + d2(created) + " kg");

    gc2::World w;
    const uint64_t a = w.create(mk(10.0)), b = w.create(mk(10.0));
    gc2::Ticket forged{424242, w.world_id(), w.epoch()};
    const gc2::Code c2 = w.commit(forged);
    gc2::Ticket wrongworld{1, w.world_id() + 100, w.epoch()};
    const gc2::Code c3 = w.commit(wrongworld);
    rec("A06", "forged / foreign ticket refused", c2 == gc2::Code::ticket_invalid &&
        c3 == gc2::Code::ticket_wrong_world && w.entity(a)->state.mass_kg == 10.0,
        std::string("forged=") + gc2::code_name(c2) + " foreign=" + gc2::code_name(c3));
}

// ============================================================ A07 lifecycle
static void a07() {
    gc2::World w, w2;
    const uint64_t a = w.create(mk(10.0)), b = w.create(mk(10.0));
    gc2::Request r; r.src = a; r.dst = b; r.seq = 1; r.mass_kg = 1.0;
    auto p1 = w.begin(r);
    w.abort(p1.ticket);
    const gc2::Code c_after_abort = w.commit(p1.ticket);

    auto p2 = w.begin(r);
    const gc2::Code c1 = w.commit(p2.ticket);
    const gc2::Code c2 = w.commit(p2.ticket);            // double commit

    const uint64_t x = w2.create(mk(5.0)), y = w2.create(mk(5.0));
    gc2::Request q; q.src = x; q.dst = y; q.seq = 1; q.mass_kg = 1.0;
    auto p3 = w2.begin(q);
    const gc2::Code c_cross = w.commit(p3.ticket);       // ticket from another world

    const bool ok = c_after_abort == gc2::Code::ticket_invalid && c1 == gc2::Code::ok &&
                    c2 == gc2::Code::ticket_used && c_cross == gc2::Code::ticket_wrong_world &&
                    w.pending_count() == 0 && w.entity(a)->state.mass_kg == 9.0;
    rec("A07", "abort->commit invalid, double commit used, cross-world refused", ok,
        std::string("abort_then_commit=") + gc2::code_name(c_after_abort) + " double=" + gc2::code_name(c2) +
        " cross=" + gc2::code_name(c_cross) + " pending=" + std::to_string(w.pending_count()));
}

// ============================================================ A08 gravity / channel overflow
static void a08() {
    gc2::World w;
    const uint64_t a = w.create(mk(10.0, {0, 0, 5.0})), b = w.create(mk(10.0, {0, 0, 1.0}));
    const bool pe0 = w.potential_energy() == 0.0;
    const bool g_bad = !w.set_gravity(true, std::numeric_limits<double>::quiet_NaN());
    const bool g_bad2 = !w.set_gravity(true, std::numeric_limits<double>::infinity());
    const bool g_ok = w.set_gravity(true, 9.80665);
    const double pe1 = w.potential_energy();
    const bool pe_ok = near(pe1, 10.0 * 9.80665 * 5.0 + 10.0 * 9.80665 * 1.0, 1e-12);
    w.mark_ledger_baseline();
    gc2::Request r; r.src = a; r.dst = b; r.seq = 1; r.mass_kg = 2.0; r.charge_C = 1.0; r.internal_energy_J = 50.0;
    const gc2::Code c = w.apply(r);
    const double resid = w.ledger_residual();
    const double grav_transfer = w.channels().gravity_J;
    const bool grav_ok = c == gc2::Code::ok && std::abs(resid) < 1e-9 && grav_transfer == 0.0;
    // mass carries its own height, so PE is conserved by the transfer; destroying b
    // books exactly b's PE (12 kg at z = 20/12 m) to gravity_J
    const double pe_b = 12.0 * 9.80665 * (20.0 / 12.0);
    const gc2::Code cd = w.destroy(b);
    const bool grav_destroy = cd == gc2::Code::ok && near(w.channels().gravity_J, pe_b, 1e-12) &&
                              std::abs(w.ledger_residual()) < 1e-9;
    rec("A08", "PE=0 without gravity, NaN/Inf gravity refused, gravity channel booked", pe0 && g_bad && g_bad2 && g_ok && pe_ok && grav_ok && grav_destroy,
        "PE(on)=" + d2(pe1) + " gravity_J(transfer)=" + d2(grav_transfer) + " residual=" + d2(resid) +
        " gravity_J(destroy)=" + d2(w.channels().gravity_J) + " expect=" + d2(pe_b));

    // channel overflow: a commit that would overflow kinetic_J must be refused with no state change
    gc2::World w3;
    const uint64_t a3 = w3.create(mk(1.0, {}, {1e154, 0, 0})), b3 = w3.create(mk(1.0, {}, {0, 0, 0}));
    w3.channels_for_test().kinetic_J = std::numeric_limits<double>::max();
    gc2::Request r3; r3.src = a3; r3.dst = b3; r3.seq = 1; r3.mass_kg = 0.5;
    const gc2::Code c3 = w3.apply(r3);
    const bool ok3 = c3 == gc2::Code::overflow && w3.entity(a3)->state.mass_kg == 1.0 &&
                     w3.entity(a3)->revision == 1;
    rec("A08", "channel overflow refused, state untouched", ok3,
        std::string("apply=") + gc2::code_name(c3));
}

// ============================================================ A09 overflowing finite sums
static void a09() {
    gc2::World w;
    const uint64_t a = w.create(mk(1.5e308)), b = w.create(mk(1.5e308));
    gc2::Request r; r.src = a; r.dst = b; r.seq = 1; r.mass_kg = 1e308;
    const gc2::Code c = w.apply(r);
    const bool ok = c == gc2::Code::overflow && w.entity(a)->state.mass_kg == 1.5e308 &&
                    w.entity(b)->state.mass_kg == 1.5e308;
    rec("A09", "finite operands with overflowing sum -> overflow, no change", ok,
        std::string("apply=") + gc2::code_name(c));
}

// ============================================================ A10 lifetime / destroy
static void a10() {
    gc2::World w;
    uct::State bad = mk(0.0);
    gc2::Code cc = gc2::Code::ok;
    const uint64_t badid = w.create(bad, &cc);
    const bool inv = badid == 0 && cc == gc2::Code::invalid_state;
    const uint64_t a = w.create(mk(10.0, {}, {}, 1000.0, 3.0)), b = w.create(mk(10.0));
    w.mark_ledger_baseline();
    const gc2::Code ret = w.retire(a);
    gc2::Request r; r.src = a; r.dst = b; r.seq = 1; r.mass_kg = 10.0;   // full mass
    const gc2::Code full = w.apply(r);
    const gc2::Code d1 = w.destroy(a);
    const gc2::Code d_again = w.destroy(a);
    const bool ok = inv && ret == gc2::Code::retired_nonzero_mass && full == gc2::Code::transfer_exceeds_mass &&
                    d1 == gc2::Code::ok && d_again == gc2::Code::owner_dead &&
                    near(w.channels().destroyed_mass_kg, 10.0, 0) &&
                    near(w.channels().destroyed_charge_C, 3.0, 0) &&
                    near(w.channels().destroyed_energy_J, 1000.0, 0) &&
                    std::abs(w.ledger_residual()) < 1e-9 && w.entity(a)->alive == false;
    rec("A10", "invalid create / retire(mass>0) / full transfer refused; destroy books channels", ok,
        std::string("retire=") + gc2::code_name(ret) + " full=" + gc2::code_name(full) +
        " destroy=" + gc2::code_name(d1) + " destroyed_mass=" + d2(w.channels().destroyed_mass_kg) +
        " residual=" + d2(w.ledger_residual()));
}

// ============================================================ A11 payload / canonical encoding
static void a11() {
    gc2::World w;
    const uint64_t a = w.create(mk(10.0, {}, {}, 1000.0, 5.0)), b = w.create(mk(10.0, {}, {}, 1000.0, 5.0));
    w.mark_ledger_baseline();
    gc2::Request r; r.src = a; r.dst = b; r.seq = 1; r.mass_kg = 1.0; r.charge_C = -3.0; r.internal_energy_J = 10.0;
    const gc2::Code c1 = w.apply(r);
    const bool q_ok = near(w.entity(a)->state.charge_C, 8.0, 0) && near(w.entity(b)->state.charge_C, 2.0, 0);

    gc2::Request neg = r; neg.seq = 2; neg.mass_kg = 0.0; neg.charge_C = 0.0; neg.internal_energy_J = -5.0;
    const gc2::Code c_neg = w.apply(neg);                      // signed U transfer (dst -> src) is legal
    gc2::Request neg2 = r; neg2.seq = 5; neg2.mass_kg = 0.0; neg2.charge_C = 0.0; neg2.internal_energy_J = 5000.0;
    const gc2::Code c_neg2 = w.apply(neg2);                    // U_src would go negative -> validation_failed

    gc2::Request z1 = r; z1.seq = 3; z1.mass_kg = 0.0; z1.charge_C = 0.0; z1.internal_energy_J = 0.0;
    const gc2::Code cz1 = w.apply(z1);
    gc2::Request z2 = z1; z2.mass_kg = -0.0; z2.charge_C = -0.0; z2.internal_energy_J = -0.0;
    const gc2::Code cz2 = w.apply(z2);                        // -0.0 must be the same payload
    const bool negzero = cz1 == gc2::Code::ok && cz2 == gc2::Code::ok;

    gc2::Request nan = r; nan.seq = 4; nan.mass_kg = std::numeric_limits<double>::quiet_NaN();
    const gc2::Code c_nan = w.apply(nan);
    const bool nan_ok = c_nan == gc2::Code::nonfinite;

    // exact payload equality: one bit of mass differs -> conflict (no hash aliasing)
    gc2::Request rbit = r; rbit.mass_kg = std::nextafter(1.0, 2.0);
    const gc2::Code c_bit = w.apply(rbit);
    const bool bit_ok = c_bit == gc2::Code::payload_mismatch;

    const bool ok = c1 == gc2::Code::ok && q_ok && c_neg == gc2::Code::ok &&
                    c_neg2 == gc2::Code::validation_failed && negzero &&
                    nan_ok && bit_ok && std::abs(w.ledger_residual()) < 1e-9;
    rec("A11", "signed charge, signed U, negative-U refusal, -0.0 normalisation, NaN, exact payload bits", ok,
        std::string("charge=") + gc2::code_name(c1) + " signedU=" + gc2::code_name(c_neg) +
        " negU=" + gc2::code_name(c_neg2) +
        " -0=" + gc2::code_name(cz2) + " nan=" + gc2::code_name(c_nan) + " bit=" + gc2::code_name(c_bit));
}

// ============================================================ A12 noexcept / no residue
static void a12() {
    static_assert(noexcept(std::declval<gc2::World&>().commit(std::declval<const gc2::Ticket&>())),
                  "commit must be noexcept");
    gc2::World w;
    const uint64_t a = w.create(mk(10.0)), b = w.create(mk(10.0));
    gc2::Request bad; bad.src = a; bad.dst = b; bad.seq = 1; bad.mass_kg = 100.0;   // > mass
    auto pr = w.begin(bad);
    const bool p0 = pr.code == gc2::Code::transfer_exceeds_mass && w.pending_count() == 0;
    // failed commit leaves no pending record and no state change
    gc2::Request good; good.src = a; good.dst = b; good.seq = 2; good.mass_kg = 1.0;
    auto pg = w.begin(good);
    const uint64_t c = w.create(mk(1.0)); (void)c;          // epoch bumps -> commit refuses
    const gc2::Code cc = w.commit(pg.ticket);
    const bool p1 = cc == gc2::Code::stale_epoch && w.pending_count() == 0 &&
                    w.entity(a)->state.mass_kg == 10.0 && w.entity(b)->state.mass_kg == 10.0;
    rec("A12", "commit noexcept; refused prepare/commit leave no pending record", p0 && p1,
        std::string("bad_prepare=") + gc2::code_name(pr.code) + " commit=" + gc2::code_name(cc));
}

// ============================================================ B: bounded idempotency
static void b01() {
    gc2::World w(1, /*window=*/8);
    const uint64_t a = w.create(mk(1000.0)), b = w.create(mk(1000.0));
    w.mark_ledger_baseline();
    int okc = 0;
    for (uint64_t s = 1; s <= 20; ++s) {
        gc2::Request r; r.src = a; r.dst = b; r.seq = s; r.mass_kg = 1.0;
        if (w.apply(r) == gc2::Code::ok) ++okc;
    }
    gc2::Request old; old.src = a; old.dst = b; old.seq = 5; old.mass_kg = 1.0;
    const gc2::Code c_old = w.apply(old);
    gc2::Request rep; rep.src = a; rep.dst = b; rep.seq = 20; rep.mass_kg = 1.0;
    const gc2::Code c_rep = w.apply(rep);
    gc2::Request con; con.src = a; con.dst = b; con.seq = 20; con.mass_kg = 2.0;
    const gc2::Code c_con = w.apply(con);
    gc2::Request nxt; nxt.src = a; nxt.dst = b; nxt.seq = 21; nxt.mass_kg = 1.0;
    const gc2::Code c_nxt = w.apply(nxt);
    const bool ok = okc == 20 && c_old == gc2::Code::too_old && c_rep == gc2::Code::ok &&
                    c_con == gc2::Code::payload_mismatch && c_nxt == gc2::Code::ok &&
                    near(w.entity(a)->state.mass_kg, 1000.0 - 21.0, 0) &&
                    w.idem().entries() <= 8 && std::abs(w.ledger_residual()) < 1e-9;
    rec("B01", "window: evicted seq -> too_old (never re-applied); replay; conflict; next", ok,
        std::string("old=") + gc2::code_name(c_old) + " replay=" + gc2::code_name(c_rep) +
        " conflict=" + gc2::code_name(c_con) + " next=" + gc2::code_name(c_nxt) +
        " entries=" + std::to_string(w.idem().entries()) + " mass_a=" + d2(w.entity(a)->state.mass_kg));
}

static void b02() {
    gc2::World w(1, 8);
    const uint64_t a = w.create(mk(100.0)), b = w.create(mk(100.0));
    (void)b;
    gc2::Code c[6];
    const uint64_t seqs[5] = {1, 3, 5, 2, 3};
    for (int i = 0; i < 5; ++i) {
        gc2::Request r; r.src = a; r.dst = b; r.seq = seqs[i]; r.mass_kg = 1.0;
        c[i] = w.apply(r);
    }
    // seq 3 replay (gap at 2 was later filled): seq 5 then 3 -> 3 is in window and recorded
    gc2::Request r5; r5.src = a; r5.dst = b; r5.seq = 5; r5.mass_kg = 1.0;
    c[5] = w.apply(r5);
    const bool ok = c[0] == gc2::Code::ok && c[1] == gc2::Code::ok && c[2] == gc2::Code::ok &&
                    c[3] == gc2::Code::ok && c[4] == gc2::Code::ok && c[5] == gc2::Code::ok &&
                    near(w.entity(a)->state.mass_kg, 96.0, 0);
    rec("B02", "out-of-order with gaps: fresh gap applied once, replays no-op", ok,
        "mass_a=" + d2(w.entity(a)->state.mass_kg));
}

static void b03() {
    gc2::World w(1, 16);
    const uint64_t a = w.create(mk(100.0)), b = w.create(mk(100.0));
    for (uint64_t s = 1; s <= 30; ++s) {
        gc2::Request r; r.src = a; r.dst = b; r.seq = s; r.mass_kg = 1.0;
        w.apply(r);
    }
    const std::string blob = w.idem().serialize();
    gc2::IdemLog log2(16);
    std::string err;
    const bool parsed = log2.deserialize(blob, err);
    gc2::Code st = gc2::Code::ok;
    const auto lk_replay = log2.lookup(a, w.entity(a)->generation, 25, gc2::make_payload([] {
        gc2::Request r; r.mass_kg = 1.0; return r; }()), &st);
    gc2::Code st2 = gc2::Code::ok;
    gc2::Request r25; r25.src = a; r25.dst = b; r25.seq = 25; r25.mass_kg = 1.0;
    const auto lk_ok = log2.lookup(a, w.entity(a)->generation, 25, gc2::make_payload(r25), &st2);
    gc2::Request r10; r10.src = a; r10.dst = b; r10.seq = 10; r10.mass_kg = 1.0;
    const auto lk_old = log2.lookup(a, w.entity(a)->generation, 10, gc2::make_payload(r10), &st2);
    std::string bad = blob; bad[bad.size() / 2] ^= 1;
    gc2::IdemLog log3(16);
    std::string err3;
    const bool corrupt_refused = !log3.deserialize(bad, err3);
    const bool ok = parsed && lk_ok == gc2::IdemLog::Lookup::replay && st2 == gc2::Code::ok &&
                    lk_old == gc2::IdemLog::Lookup::too_old && corrupt_refused &&
                    lk_replay == gc2::IdemLog::Lookup::conflict;
    rec("B03", "journal serialize/deserialize, corrupt refused, window semantics survive restart", ok,
        "parsed=" + std::to_string(parsed) + " corrupt_refused=" + std::to_string(corrupt_refused) +
        " old=" + std::to_string((int)lk_old));
}

static void b04() {
    gc2::World w(1, 16);
    const uint64_t a = w.create(mk(100.0)), b = w.create(mk(100.0));
    gc2::Request r; r.src = a; r.dst = b; r.seq = 5; r.mass_kg = 1.0;
    const gc2::Code c1 = w.apply(r);
    w.destroy(a);
    const uint64_t a2 = w.create(mk(100.0));
    gc2::Request r2; r2.src = a2; r2.dst = b; r2.seq = 5; r2.mass_kg = 1.0;   // same seq, new generation
    const gc2::Code c2 = w.apply(r2);
    gc2::Request r3 = r;   // old identity -> owner_dead
    const gc2::Code c3 = w.apply(r3);
    const bool ok = c1 == gc2::Code::ok && c2 == gc2::Code::ok && c3 == gc2::Code::owner_dead &&
                    near(w.entity(a2)->state.mass_kg, 99.0, 0);
    rec("B04", "new generation restarts the seq space; old identity -> owner_dead", ok,
        std::string("c1=") + gc2::code_name(c1) + " c2=" + gc2::code_name(c2) + " c3=" + gc2::code_name(c3));
}

static void b05() {
    // replay after eviction must not change state
    gc2::World w(1, 4);
    const uint64_t a = w.create(mk(100.0)), b = w.create(mk(100.0));
    for (uint64_t s = 1; s <= 10; ++s) { gc2::Request r; r.src = a; r.dst = b; r.seq = s; r.mass_kg = 1.0; w.apply(r); }
    const double m_before = w.entity(a)->state.mass_kg;
    const uint64_t rev_before = w.entity(a)->revision;
    gc2::Request r3; r3.src = a; r3.dst = b; r3.seq = 3; r3.mass_kg = 1.0;
    const gc2::Code c = w.apply(r3);
    const bool ok = c == gc2::Code::too_old && w.entity(a)->state.mass_kg == m_before &&
                    w.entity(a)->revision == rev_before;
    rec("B05", "replay after eviction -> too_old, state and revision untouched", ok,
        std::string("apply=") + gc2::code_name(c));
}

// ============================================================ C: property tests (H05)
struct LDOracle {
    long double mass = 0, charge = 0, energy = 0;
    long double px = 0, py = 0, pz = 0, lx = 0, ly = 0, lz = 0;
};

static LDOracle oracle_of(const uct::State& s) {
    LDOracle o;
    o.mass = s.mass_kg; o.charge = s.charge_C;
    const long double px = s.momentum_kgms.x, py = s.momentum_kgms.y, pz = s.momentum_kgms.z;
    o.px = px; o.py = py; o.pz = pz;
    o.lx = s.angular_momentum_kgm2s.x; o.ly = s.angular_momentum_kgm2s.y; o.lz = s.angular_momentum_kgm2s.z;
    // KE from the independent definition: 0.5*|P|^2/m + 0.5 * w . (I w)
    const long double ke_orb = 0.5L * (px * px + py * py + pz * pz) / (long double)s.mass_kg;
    uct::Derived d; std::string e;
    long double ke_spin = 0;
    if (uct::derive(s, d, e)) ke_spin = 0.5L * (long double)d.omega_rad_s.dot(s.inertia_kgm2 * d.omega_rad_s);
    o.energy = (long double)s.internal_energy_J + ke_orb + ke_spin;
    return o;
}

static void c01() {
    std::mt19937_64 rng(0xC0FFEEULL);
    std::uniform_real_distribution<double> u01(0.0, 1.0);
    gc2::World w(1, 1024);
    auto random_state = [&](int nspecies) {
        uct::State s;
        s.mass_kg = 0.1 + 100.0 * u01(rng);
        s.com_m = {20.0 * u01(rng) - 10.0, 20.0 * u01(rng) - 10.0, 20.0 * u01(rng) - 10.0};
        s.momentum_kgms = {20.0 * u01(rng) - 10.0, 20.0 * u01(rng) - 10.0, 20.0 * u01(rng) - 10.0};
        s.angular_momentum_kgm2s = {2.0 * u01(rng) - 1.0, 2.0 * u01(rng) - 1.0, 2.0 * u01(rng) - 1.0};
        const double a = 0.05 + u01(rng), b2 = 0.05 + u01(rng), c = 0.05 + u01(rng);
        s.inertia_kgm2.m[0][0] = a; s.inertia_kgm2.m[1][1] = b2; s.inertia_kgm2.m[2][2] = c;
        s.internal_energy_J = 1.0 + 1000.0 * u01(rng);
        s.charge_C = 20.0 * u01(rng) - 10.0;
        s.temperature_K = 300.0; s.volume_m3 = 0.01;
        if (nspecies > 0) {
            s.mode = uct::CompositionMode::Known;
            double left = s.mass_kg;
            for (int i = 0; i < nspecies; ++i) {
                const double part = (i == nspecies - 1) ? left : left * (0.2 + 0.5 * u01(rng)) / (nspecies - i);
                s.composition.push_back({(uint32_t)(i + 1), part});
                left -= part;
            }
            s.composition.back().mass_kg += left;
        }
        return s;
    };
    const int N = 100000;
    int okc = 0, refused = 0, bad = 0;
    double max_rel = 0.0;
    uint64_t seq = 0;
    const uint64_t a = w.create(random_state(3)), b = w.create(random_state(3));
    w.mark_ledger_baseline();
    for (int i = 0; i < N; ++i) {
        if (i % 5000 == 0) {
            // occasionally re-seed states to keep the walk inside valid ranges
            const uint64_t na = w.create(random_state(3)), nb = w.create(random_state(3));
            (void)na; (void)nb;
        }
        const uint64_t s_id = (i % 2 == 0) ? a : b;
        const uint64_t d_id = (i % 2 == 0) ? b : a;
        const gc2::Entity* es = w.entity(s_id);
        if (!es || !es->alive) continue;
        gc2::Request r; r.src = s_id; r.dst = d_id; r.seq = ++seq;
        const double ms = es->state.mass_kg;
        r.mass_kg = (u01(rng) < 0.02) ? ms * (1.0 + u01(rng)) : ms * 0.9 * u01(rng);
        r.charge_C = (2.0 * u01(rng) - 1.0) * 5.0;
        r.internal_energy_J = (2.0 * u01(rng) - 0.5) * es->state.internal_energy_J * 0.5;
        const LDOracle o_before = [&] { LDOracle o = oracle_of(es->state); LDOracle od = oracle_of(w.entity(d_id)->state);
            o.mass += od.mass; o.charge += od.charge; o.energy += od.energy; o.px += od.px; o.py += od.py; o.pz += od.pz;
            o.lx += od.lx; o.ly += od.ly; o.lz += od.lz; return o; }();
        const double E0 = w.closed_energy() + w.channels().outflow();
        const double ma0 = w.entity(s_id)->state.mass_kg, mb0 = w.entity(d_id)->state.mass_kg;
        const uint64_t ra0 = w.entity(s_id)->revision, rb0 = w.entity(d_id)->revision;
        const gc2::Code c = w.apply(r);
        if (c == gc2::Code::ok) {
            ++okc;
            const LDOracle o_after = [&] { LDOracle o = oracle_of(w.entity(s_id)->state); LDOracle od = oracle_of(w.entity(d_id)->state);
                o.mass += od.mass; o.charge += od.charge; o.energy += od.energy; o.px += od.px; o.py += od.py; o.pz += od.pz;
                o.lx += od.lx; o.ly += od.ly; o.lz += od.lz; return o; }();
            const double E1 = w.closed_energy() + w.channels().outflow();
            const double scale = std::max(1.0, std::abs(E0));
            const double rel = std::abs(E1 - E0) / scale;
            max_rel = std::max(max_rel, rel);
            const double ms2 = std::max(1.0, std::abs((double)o_before.mass));
            const bool good = std::abs((double)(o_after.mass - o_before.mass)) < 1e-12 * ms2 &&
                              std::abs((double)(o_after.charge - o_before.charge)) < 1e-9 &&
                              std::abs((double)(o_after.px - o_before.px)) < 1e-9 &&
                              std::abs((double)(o_after.py - o_before.py)) < 1e-9 &&
                              std::abs((double)(o_after.pz - o_before.pz)) < 1e-9 &&
                              std::abs((double)(o_after.lx - o_before.lx)) < 1e-8 &&
                              std::abs((double)(o_after.ly - o_before.ly)) < 1e-8 &&
                              std::abs((double)(o_after.lz - o_before.lz)) < 1e-8 &&
                              rel < 1e-9 && uct::validate(w.entity(s_id)->state).empty() &&
                              uct::validate(w.entity(d_id)->state).empty();
            if (!good) { ++bad; if (bad < 4) std::printf("  c01 bad at %d rel=%g\n", i, rel); }
        } else {
            ++refused;
            if (w.entity(s_id)->state.mass_kg != ma0 || w.entity(d_id)->state.mass_kg != mb0 ||
                w.entity(s_id)->revision != ra0 || w.entity(d_id)->revision != rb0 ||
                w.closed_energy() + w.channels().outflow() != E0) {
                ++bad;
                if (bad < 4) std::printf("  c01 refusal changed state at %d code=%s\n", i, gc2::code_name(c));
            }
        }
    }
    rec("C01", "100k random exchanges: independent long-double oracle, refusal leaves no trace",
        bad == 0 && okc > 80000, "ok=" + std::to_string(okc) + " refused=" + std::to_string(refused) +
        " bad=" + std::to_string(bad) + " max_rel_energy=" + d2(max_rel));
}

static void c02() {
    // 1000 species composition; sorted merge vs nested search; 1e308 scales
    uct::State s; s.mass_kg = 1000.0; s.mode = uct::CompositionMode::Known;
    for (int i = 0; i < 1000; ++i) s.composition.push_back({(uint32_t)(i + 1), 1.0});
    s.temperature_K = 300; s.volume_m3 = 1.0; s.internal_energy_J = 1000.0;
    uct::State d = s;
    gc2::World w;
    const uint64_t a = w.create(s), b = w.create(d);
    w.mark_ledger_baseline();
    gc2::Request r; r.src = a; r.dst = b; r.seq = 1; r.mass_kg = 100.0; r.charge_C = 0.0; r.internal_energy_J = 0.0;
    const auto t0 = std::chrono::steady_clock::now();
    const gc2::Code c = w.apply(r);
    const auto t1 = std::chrono::steady_clock::now();
    const uct::State& A = w.entity(a)->state; const uct::State& B = w.entity(b)->state;
    // oracle: per-species mass is extensive
    long double sa = 0, sb = 0, sdiff = 0;
    for (size_t i = 0; i < A.composition.size(); ++i) { sa += A.composition[i].mass_kg; }
    for (size_t i = 0; i < B.composition.size(); ++i) { sb += B.composition[i].mass_kg; }
    for (size_t i = 0; i < 1000; ++i) sdiff += std::abs((double)(A.composition[i].mass_kg + B.composition[i].mass_kg) - 2.0);
    const bool sorted = std::is_sorted(A.composition.begin(), A.composition.end(),
                                       [](const uct::SpeciesAmount& x, const uct::SpeciesAmount& y) { return x.species < y.species; }) &&
                        std::is_sorted(B.composition.begin(), B.composition.end(),
                                       [](const uct::SpeciesAmount& x, const uct::SpeciesAmount& y) { return x.species < y.species; });
    const bool ok = c == gc2::Code::ok && sorted && std::abs(sdiff) < 1e-9 &&
                    near((double)sa, 900.0, 1e-12) && near((double)sb, 1100.0, 1e-12) &&
                    A.composition.size() == 1000 && B.composition.size() == 1000 &&
                    std::abs(w.ledger_residual()) < 1e-9;
    rec("C02", "1000-species composition: extensive per species, canonical order, O(n+m) merge", ok,
        "apply=" + std::string(gc2::code_name(c)) + " species=" + std::to_string(B.composition.size()) +
        " us=" + std::to_string(std::chrono::duration_cast<std::chrono::microseconds>(t1 - t0).count()) +
        " sumdiff=" + d2((double)sdiff));

    // extreme scales
    gc2::World w2;
    const uint64_t e1 = w2.create(mk(1e-300, {}, {1e-300, 0, 0}), nullptr), e2 = w2.create(mk(1e300, {}, {0, 0, 0}));
    gc2::Request q; q.src = e2; q.dst = e1; q.seq = 1; q.mass_kg = 1e299;
    const gc2::Code c2 = w2.apply(q);
    gc2::Request q2; q2.src = e2; q2.dst = e1; q2.seq = 2; q2.mass_kg = 1e308;
    const gc2::Code c3 = w2.apply(q2);
    const bool ok2 = (c2 == gc2::Code::ok || c2 == gc2::Code::overflow || c2 == gc2::Code::refused_atomic) &&
                     c3 != gc2::Code::ok && uct::validate(w2.entity(e1)->state).empty() &&
                     uct::validate(w2.entity(e2)->state).empty();
    rec("C02b", "extreme scales (1e-300 .. 1e308): refused or valid, never corrupt", ok2,
        std::string("1e299=") + gc2::code_name(c2) + " 1e308=" + gc2::code_name(c3));

    // incompatible tracking modes
    uct::State known = mk(10.0); known.mode = uct::CompositionMode::Known;
    known.composition.push_back({1, 10.0});
    uct::State untracked = mk(10.0);
    gc2::World w3;
    const uint64_t k = w3.create(known), u = w3.create(untracked);
    gc2::Request r3; r3.src = k; r3.dst = u; r3.seq = 1; r3.mass_kg = 1.0;
    const gc2::Code c4 = w3.apply(r3);
    rec("C02c", "incompatible tracking modes -> composition_mismatch", c4 == gc2::Code::composition_mismatch,
        std::string("apply=") + gc2::code_name(c4));
}

static void c03() {
    // 1e6 stress operations through the bounded journal: memory and latency
    gc2::World w(1, 1024);
    const uint64_t a = w.create(mk(1e9)), b = w.create(mk(1e9));
    w.mark_ledger_baseline();
    const int N = 1000000;
    const auto t0 = std::chrono::steady_clock::now();
    uint64_t okc = 0, too_old = 0;
    for (int i = 0; i < N; ++i) {
        gc2::Request r;
        const bool reverse = (i & 1) != 0;
        r.src = reverse ? b : a; r.dst = reverse ? a : b;
        r.seq = (uint64_t)(i / 2) + 1;
        r.mass_kg = 1.0;
        const gc2::Code c = w.apply(r);
        if (c == gc2::Code::ok) ++okc;
        else if (c == gc2::Code::too_old) ++too_old;
    }
    const auto t1 = std::chrono::steady_clock::now();
    const double sec = std::chrono::duration<double>(t1 - t0).count();
    const double rel = std::abs(w.ledger_residual()) / std::max(1.0, std::abs(w.closed_energy()));
    const bool ok = rel < 1e-9 && w.idem().entries() <= 2 * 1024;
    rec("C03", "1e6 stress ops through bounded journal (2 sources, window 1024)", ok,
        "sec=" + d2(sec) + " ops/s=" + d2(N / sec) + " ok=" + std::to_string(okc) +
        " too_old=" + std::to_string(too_old) + " entries=" + std::to_string(w.idem().entries()) +
        " rel_residual=" + d2(rel));
}


// ============================================================ A13 outflow channel accounting
static void a13() {
    gc2::World w;
    const uint64_t a = w.create(mk(10.0));
    (void)a;
    w.mark_ledger_baseline();
    const bool zero = w.channels().outflow() == 0.0 && w.ledger_residual() == 0.0;
    auto probe = [&](double gc2::Channels::*f, double v, double sign) {
        gc2::Channels& c = w.channels_for_test();
        c = gc2::Channels{};
        c.*f = v;
        return std::abs(w.channels().outflow() - sign * v) < 1e-12;
    };
    const bool s_work = probe(&gc2::Channels::work_ext_J, 100.0, -1.0);   // work ON the world = inflow (CONSERVATION-CONTRACT.md §3)
    const bool s_hin = probe(&gc2::Channels::heat_in_J, 100.0, -1.0);
    const bool s_hout = probe(&gc2::Channels::heat_out_J, 100.0, +1.0);
    const bool s_rad = probe(&gc2::Channels::radiation_J, 100.0, -1.0);
    const bool s_chem = probe(&gc2::Channels::chemical_J, 100.0, -1.0);
    const bool s_field = probe(&gc2::Channels::field_J, 100.0, -1.0);
    const bool s_dest = probe(&gc2::Channels::destruction_J, 100.0, +1.0);
    const bool s_grav = probe(&gc2::Channels::gravity_J, 100.0, +1.0);
    const bool s_kin = probe(&gc2::Channels::kinetic_J, 100.0, +1.0);
    // all channels together: outflow == signed sum, and the ledger residual sees it
    gc2::Channels& c = w.channels_for_test();
    c = gc2::Channels{};
    c.work_ext_J = 3.0; c.heat_in_J = 2.0; c.heat_out_J = 5.0; c.radiation_J = 7.0;
    c.chemical_J = 11.0; c.field_J = 13.0; c.destruction_J = 17.0; c.gravity_J = 19.0; c.kinetic_J = 23.0;
    const double expect = -3.0 - 2.0 + 5.0 - 7.0 - 11.0 - 13.0 + 17.0 + 19.0 + 23.0;   // 28
    const bool sum_ok = std::abs(w.channels().outflow() - expect) < 1e-12 &&
                        std::abs(w.ledger_residual() - expect) < 1e-12;
    // signed channels: flipping the sign of an inflow term flips the sum by 2v
    c.work_ext_J = -3.0;   // work done BY the world flips the sign term by +6
    const bool signed_ok = std::abs(w.channels().outflow() - (expect + 6.0)) < 1e-12;
    const bool ok = zero && s_work && s_hin && s_hout && s_rad && s_chem && s_field && s_dest && s_grav && s_kin &&
                    sum_ok && signed_ok;
    rec("A13", "outflow channel accounting: every channel has the documented sign, ledger residual == outflow", ok,
        std::string("zero=") + std::to_string(zero) + " signs=" + std::to_string(s_work) + std::to_string(s_hin) +
        std::to_string(s_hout) + std::to_string(s_rad) + std::to_string(s_chem) + std::to_string(s_field) +
        std::to_string(s_dest) + std::to_string(s_grav) + std::to_string(s_kin) + " sum=" + d2(w.channels().outflow()) +
        " expect=" + d2(expect) + " residual=" + d2(w.ledger_residual()));
}

int main(int argc, char** argv) {
    const std::string out = (argc > 1) ? argv[1] : "";
    a01(); a02(); a03(); a04(); a05(); a06(); a07(); a08(); a09(); a10(); a11(); a12(); a13();
    b01(); b02(); b03(); b04(); b05();
    c01(); c02(); c03();
    std::printf("\nTOTAL %d: PASS %d FAIL %d\n", g_pass + g_fail, g_pass, g_fail);
    if (!out.empty()) {
        std::ofstream f(out);
        f << "{\n \"suite\": \"GRAND-CONVERGENCE-HAIKU-1/gc2_tests\",\n \"pass\": " << g_pass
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
