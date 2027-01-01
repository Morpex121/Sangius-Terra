// GRAND-CONVERGENCE-HAIKU-1 · TESTS/channels_tests.cpp · 01_TRANSACTIONS item 3
//
// Map of all 12 energy/bookkeeping channels of gc2::Channels from the sources
// (SOURCE/gc2.hpp, uct.hpp, thermo_cycle.hpp, em_core.hpp, CONSERVATION-CONTRACT):
//
//   #  field                kind        writer(s)                      meaning
//   1  work_ext_J           energy      exchange(work_ext)             external work ON the world (+ in)
//   2  heat_in_J            energy      exchange(heat_in)              heat delivered by a declared source
//   3  heat_out_J           energy      exchange(heat_out)             heat removed to a declared sink
//   4  radiation_J          energy      exchange(radiation)            net radiative exchange (signed)
//   5  chemical_J           energy      exchange(chemical)             stored chemical energy change (signed)
//   6  field_J              energy      exchange(field)                field (electromagnetic) energy exchange (signed)
//   7  destruction_J        energy      destroy()                      U+KE of a destroyed holder (fracture/dissipation)
//   8  gravity_J            energy      destroy() (and transfer dpe)   work against gravity: PE removed/redistributed
//   9  kinetic_J            energy      transfer (dke)                 KE defect of a mass transfer (dissipation/absorption)
//   10 destroyed_energy_J   audit       destroy()                      U+KE+PE of a destroyed holder (mirror, not in outflow)
//   11 destroyed_mass_kg    audit       destroy()                      matter that left the world
//   12 destroyed_charge_C   audit       destroy()                      charge that left the world
//
// The six boundary channels (1..6) are written ONLY by exchange() (D14).
// The six internal/bookkeeping channels (7..12) are written by transfer/destroy.
// No channel is ever closed with fictitious heat: an internal transfer touches
// only kinetic_J / gravity_J; heat_* change only on an explicit exchange().
//
// Energy forms are kept apart:
//   U    = State::internal_energy_J            (holder internal energy, extensive)
//   KE   = uct::derive().kinetic_J             (orbital + spin, derived from P, L, I)
//   PE   = g * sum(m_i * z_i)                  (only when use_gravity is on)
//   chemical / field = boundary LABELS in Channels; the energy itself is stored in U
//   (there is no separate chemical or electrostatic state variable in uct::State;
//    em_core.hpp has its own charge-set electrostatic energy, not connected to gc2)
//   work_ext = external work across the boundary (sign: work ON the world, + in)
//
// Tolerances: ledger residual <= 1e-11 * max(1, |E|) J; mass pair sum <= 1e-12 * max(1, m) kg.
//
// Build: g++ -std=c++20 -O2 -ffp-contract=off -fno-fast-math \
//        -I base/project/Source/Game/AM/Convergence -I SOURCE TESTS/channels_tests.cpp -o channels_tests
// Run:   ./channels_tests out.json map.json
#include "gc2.hpp"

#include <cmath>
#include <cstdint>
#include <cstdio>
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
static gc2::Exchange ex(uint64_t id, uint64_t seq, double e, gc2::ExchangeChannel ch) {
    gc2::Exchange x; x.entity = id; x.seq = seq; x.energy_J = e; x.channel = ch; return x;
}
static double ledger_scale(const gc2::World& w) {
    return std::max(1.0, std::abs(w.closed_energy()) + std::abs(w.channels().outflow()));
}
static bool ledger_ok(const gc2::World& w) {
    return std::abs(w.ledger_residual()) <= 1e-11 * ledger_scale(w);
}
// independent re-computation of Channels::outflow() from the sign table
static double outflow_by_hand(const gc2::Channels& c) {
    return -c.work_ext_J + c.heat_out_J - c.heat_in_J - c.radiation_J - c.chemical_J -
           c.field_J + c.destruction_J + c.gravity_J + c.kinetic_J;
}

// M01 — all 12 channels are written by a real path in one scripted sequence
static void m01() {
    gc2::World w(1, 16);
    w.set_gravity(true, 9.80665);
    uct::Mat3 I; I.m[0][0] = I.m[1][1] = I.m[2][2] = 1.0;
    uct::State S = mk(10.0, {0, 0, 2.0}, {6, 0, 0}, 1000.0, 2.0); S.inertia_kgm2 = I;
    uct::State D = mk(5.0, {1, 0, 0.5}, {-3, 0, 0}, 500.0, -1.0); D.inertia_kgm2 = I;
    const uint64_t a = w.create(S), b = w.create(D);
    w.mark_ledger_baseline();
    const gc2::Code c1 = w.apply(req(a, b, 1, 1.0, 0.5, 10.0));       // kinetic_J (and maybe gravity)
    const gc2::Code c2 = w.exchange(ex(a, 1, 40.0, gc2::ExchangeChannel::heat_in));
    const gc2::Code c3 = w.exchange(ex(a, 2, -10.0, gc2::ExchangeChannel::heat_out));
    const gc2::Code c4 = w.exchange(ex(a, 3, 5.0, gc2::ExchangeChannel::radiation));
    const gc2::Code c5 = w.exchange(ex(a, 4, 7.0, gc2::ExchangeChannel::chemical));
    const gc2::Code c6 = w.exchange(ex(a, 5, -3.0, gc2::ExchangeChannel::field));
    const gc2::Code c7 = w.exchange(ex(a, 6, 11.0, gc2::ExchangeChannel::work_ext));
    const uint64_t z = w.create(mk(4.0, {0, 0, 3.0}, {0, 0, 0}, 300.0, 0.5));
    const gc2::Code c8 = w.destroy(z);                                 // destruction/destroyed/gravity
    const gc2::Channels& ch = w.channels();
    const bool all_written = ch.work_ext_J != 0.0 && ch.heat_in_J != 0.0 && ch.heat_out_J != 0.0 &&
                             ch.radiation_J != 0.0 && ch.chemical_J != 0.0 && ch.field_J != 0.0 &&
                             ch.destruction_J != 0.0 && ch.gravity_J != 0.0 && ch.kinetic_J != 0.0 &&
                             ch.destroyed_energy_J != 0.0 && ch.destroyed_mass_kg != 0.0 &&
                             ch.destroyed_charge_C != 0.0;
    const bool codes = c1 == gc2::Code::ok && c2 == gc2::Code::ok && c3 == gc2::Code::ok &&
                       c4 == gc2::Code::ok && c5 == gc2::Code::ok && c6 == gc2::Code::ok &&
                       c7 == gc2::Code::ok && c8 == gc2::Code::ok;
    rec("M01", "all 12 Channels fields are written by real paths (6 exchange + transfer + destroy)", all_written && codes,
        "work_ext=" + d2(ch.work_ext_J) + " heat_in=" + d2(ch.heat_in_J) + " heat_out=" + d2(ch.heat_out_J) +
        " radiation=" + d2(ch.radiation_J) + " chemical=" + d2(ch.chemical_J) + " field=" + d2(ch.field_J) +
        " destruction=" + d2(ch.destruction_J) + " gravity=" + d2(ch.gravity_J) + " kinetic=" + d2(ch.kinetic_J) +
        " destroyed_energy=" + d2(ch.destroyed_energy_J) + " destroyed_mass=" + d2(ch.destroyed_mass_kg) +
        " destroyed_charge=" + d2(ch.destroyed_charge_C));
}

// M02 — outflow sign table
static void m02() {
    gc2::Channels c;
    c.work_ext_J = 11.0; c.heat_in_J = 40.0; c.heat_out_J = 10.0; c.radiation_J = 5.0;
    c.chemical_J = 7.0; c.field_J = -3.0; c.destruction_J = 100.0; c.gravity_J = 2.0; c.kinetic_J = 6.0;
    const double expect = -11.0 + 10.0 - 40.0 - 5.0 - 7.0 - (-3.0) + 100.0 + 2.0 + 6.0;
    const bool ok = c.outflow() == expect && c.outflow() == outflow_by_hand(c);
    rec("M02", "outflow() == sign table (-work_ext + heat_out - heat_in - radiation - chemical - field + destruction + gravity + kinetic)", ok,
        "outflow=" + d2(c.outflow()) + " expect=" + d2(expect));
}

// M03 — U, KE, PE are distinct; transfer books KE defect to kinetic_J, PE stays conserved
static void m03() {
    uct::Mat3 I; I.m[0][0] = I.m[1][1] = I.m[2][2] = 1.0;
    uct::State S = mk(2.0, {0, 0, 5.0}, {6, 0, 0}, 1000.0); S.inertia_kgm2 = I;
    uct::State D = mk(3.0, {1, 0, 1.0}, {-3, 0, 0}, 500.0); D.inertia_kgm2 = I;
    gc2::World w(1, 16);
    w.set_gravity(true, 9.80665);
    const uint64_t a = w.create(S), b = w.create(D);
    w.mark_ledger_baseline();
    const double U0 = w.internal_energy(), KE0 = w.kinetic_energy(), PE0 = w.potential_energy();
    const double E0 = U0 + KE0 + PE0;
    const gc2::Code c = w.apply(req(a, b, 1, 1.0, 0.0, 0.0));
    const double U1 = w.internal_energy(), KE1 = w.kinetic_energy(), PE1 = w.potential_energy();
    const gc2::Channels& ch = w.channels();
    const bool U_kept = U1 == U0;                                // no internal energy was transferred
    const bool KE_defect = std::abs((KE0 - KE1) - ch.kinetic_J) <= 1e-12 * std::max(1.0, KE0);
    const bool PE_kept = std::abs(PE0 - PE1) <= 1e-12 * std::max(1.0, PE0);
    const bool grav_kept = std::abs(ch.gravity_J) <= 1e-12 * std::max(1.0, PE0);
    const bool ledger = ledger_ok(w) && std::abs((U1 + KE1 + PE1) + ch.outflow() - E0) <= 1e-11 * std::max(1.0, E0);
    rec("M03", "U/KE/PE distinct: transfer keeps U and PE, books dKE to kinetic_J; closed+outflow constant",
        c == gc2::Code::ok && U_kept && KE_defect && PE_kept && grav_kept && ledger,
        "dU=" + d2(U1 - U0) + " dKE=" + d2(KE1 - KE0) + " kinetic_J=" + d2(ch.kinetic_J) +
        " dPE=" + d2(PE1 - PE0) + " gravity_J=" + d2(ch.gravity_J) + " residual=" + d2(w.ledger_residual()));
}

// M04 — the six boundary channels are signed labels: exchange moves U and books the label
static void m04() {
    gc2::World w(1, 16);
    const uint64_t a = w.create(mk(10.0, {}, {}, 1000.0));
    w.mark_ledger_baseline();
    const double E0 = w.closed_energy();
    const gc2::Code c1 = w.exchange(ex(a, 1, 100.0, gc2::ExchangeChannel::heat_in));
    const gc2::Code c2 = w.exchange(ex(a, 2, -250.0, gc2::ExchangeChannel::heat_out));
    const gc2::Code c3 = w.exchange(ex(a, 3, 40.0, gc2::ExchangeChannel::radiation));
    const gc2::Code c4 = w.exchange(ex(a, 4, 5.0, gc2::ExchangeChannel::chemical));
    const gc2::Code c5 = w.exchange(ex(a, 5, -7.0, gc2::ExchangeChannel::field));
    const gc2::Code c6 = w.exchange(ex(a, 6, 300.0, gc2::ExchangeChannel::work_ext));
    const gc2::Channels& ch = w.channels();
    const double sum = 100.0 - 250.0 + 40.0 + 5.0 - 7.0 + 300.0;   // = 188 J into the world
    const bool ok = c1 == gc2::Code::ok && c2 == gc2::Code::ok && c3 == gc2::Code::ok &&
                    c4 == gc2::Code::ok && c5 == gc2::Code::ok && c6 == gc2::Code::ok &&
                    w.entity(a)->state.internal_energy_J == 1000.0 + sum &&
                    ch.heat_in_J == 100.0 && ch.heat_out_J == 250.0 && ch.radiation_J == 40.0 &&
                    ch.chemical_J == 5.0 && ch.field_J == -7.0 && ch.work_ext_J == 300.0 &&
                    std::abs(w.closed_energy() - E0 - sum) < 1e-9 &&
                    std::abs(ch.outflow() + sum) < 1e-9 && ledger_ok(w);
    rec("M04", "six boundary channels: signed exchange moves U by e and books the label; closed+outflow constant", ok,
        "U=" + d2(w.entity(a)->state.internal_energy_J) + " outflow=" + d2(ch.outflow()) +
        " residual=" + d2(w.ledger_residual()));
}

// M05 — no fictitious heat: internal transfers/destroys never write the six boundary channels
static void m05() {
    std::mt19937_64 rng(0x5EED2026ULL);
    std::uniform_real_distribution<double> u01(0.0, 1.0);
    gc2::World w(1, 64);
    w.set_gravity(true, 9.80665);
    const int N = 200;
    std::vector<uint64_t> ids;
    uct::Mat3 I5; I5.m[0][0] = I5.m[1][1] = I5.m[2][2] = 1.0;
    for (int i = 0; i < 12; ++i) {
        uct::State s = mk(10.0 + 5.0 * u01(rng), {u01(rng), u01(rng), u01(rng)},
                          {2.0 * u01(rng) - 1.0, 0, 0}, 500.0 + 500.0 * u01(rng), u01(rng));
        s.inertia_kgm2 = I5;
        ids.push_back(w.create(s));
    }
    w.mark_ledger_baseline();
    int okc = 0;
    for (int i = 0; i < N; ++i) {
        const uint64_t a = ids[i % ids.size()], b = ids[(i + 3) % ids.size()];
        const double m = 0.1 + 0.5 * u01(rng);
        gc2::Code c = w.apply(req(a, b, (uint64_t)(i + 1), m, 0.1 * (u01(rng) - 0.5), 1.0 * (u01(rng) - 0.5)));
        if (c == gc2::Code::ok) ++okc;
        if (i % 50 == 49) {
            // destroy only: create() is world construction and is NOT channel-booked (see M10)
            const uint64_t z = ids[8 + (i / 50) % 4];
            w.destroy(z);
        }
    }
    const gc2::Channels& ch = w.channels();
    const bool no_boundary = ch.work_ext_J == 0.0 && ch.heat_in_J == 0.0 && ch.heat_out_J == 0.0 &&
                             ch.radiation_J == 0.0 && ch.chemical_J == 0.0 && ch.field_J == 0.0;
    const double expected_out = ch.destruction_J + ch.gravity_J + ch.kinetic_J;
    const bool ok = okc > 100 && no_boundary && std::abs(ch.outflow() - expected_out) < 1e-9 && ledger_ok(w);
    rec("M05", "no fictitious heat: 200 transfers + destroys write only internal channels; boundary channels stay 0", ok,
        "ok=" + std::to_string(okc) + " kinetic=" + d2(ch.kinetic_J) + " gravity=" + d2(ch.gravity_J) +
        " destruction=" + d2(ch.destruction_J) + " residual=" + d2(w.ledger_residual()));
}

// M06 — destroy: matter leaves only here; mass/charge/U+KE/PE booked, relations hold
static void m06() {
    gc2::World w(1, 16);
    w.set_gravity(true, 9.80665);
    uct::Mat3 I; I.m[0][0] = I.m[1][1] = I.m[2][2] = 1.0;
    uct::State s = mk(4.0, {0, 0, 3.0}, {2, 0, 0}, 300.0, 1.5); s.inertia_kgm2 = I;
    const uint64_t a = w.create(s);
    w.mark_ledger_baseline();
    const double E0 = w.closed_energy();
    const gc2::Code c = w.destroy(a);
    const gc2::Channels& ch = w.channels();
    uct::Derived d; std::string e;
    uct::derive(s, d, e);
    const double pe = 4.0 * 9.80665 * 3.0;
    const double uke = 300.0 + d.kinetic_J;
    const bool ok = c == gc2::Code::ok && ch.destroyed_mass_kg == 4.0 && ch.destroyed_charge_C == 1.5 &&
                    std::abs(ch.destruction_J - uke) <= 1e-9 * std::max(1.0, uke) &&
                    std::abs(ch.gravity_J - pe) <= 1e-9 * std::max(1.0, pe) &&
                    std::abs(ch.destroyed_energy_J - (uke + pe)) <= 1e-9 * std::max(1.0, uke + pe) &&
                    std::abs((E0 - w.closed_energy()) - ch.outflow()) <= 1e-9 * std::max(1.0, E0) &&
                    ledger_ok(w) && w.entity(a)->alive == false;
    rec("M06", "destroy: mass/charge to destroyed_*; U+KE to destruction_J; PE to gravity_J; destroyed_energy = U+KE+PE", ok,
        "destruction=" + d2(ch.destruction_J) + " gravity=" + d2(ch.gravity_J) +
        " destroyed_energy=" + d2(ch.destroyed_energy_J) + " residual=" + d2(w.ledger_residual()));
}

// M07 — electrical: charge is a conserved quantity, not an energy; no electrostatic state in uct/gc2
static void m07() {
    gc2::World w(1, 16);
    const uint64_t a = w.create(mk(10.0, {}, {}, 1000.0, 5.0));
    const uint64_t b = w.create(mk(10.0, {}, {}, 1000.0, -2.0));
    w.mark_ledger_baseline();
    const double E0 = w.closed_energy();
    const gc2::Code c = w.apply(req(a, b, 1, 0.0, 3.0, 0.0));    // charge only, no mass, no energy
    const bool ok = c == gc2::Code::ok && w.entity(a)->state.charge_C == 2.0 &&
                    w.entity(b)->state.charge_C == 1.0 &&
                    w.entity(a)->state.mass_kg == 10.0 && w.entity(b)->state.mass_kg == 10.0 &&
                    w.closed_energy() == E0 && w.channels().field_J == 0.0 &&
                    w.channels().outflow() == 0.0 && ledger_ok(w);
    rec("M07", "electrical: charge transfer is conserved and carries no energy; no electrostatic state in uct/gc2", ok,
        "q_a=" + d2(w.entity(a)->state.charge_C) + " q_b=" + d2(w.entity(b)->state.charge_C) +
        " dE=" + d2(w.closed_energy() - E0) + " field_J=" + d2(w.channels().field_J));
}

// M08 — boundary values: NaN/Inf/0, mass 0, mass == holder mass, nextafter, no zero-mass holder
static void m08() {
    gc2::World w(1, 16);
    const uint64_t a = w.create(mk(10.0, {}, {}, 1000.0)), b = w.create(mk(10.0));
    w.mark_ledger_baseline();
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double inf = std::numeric_limits<double>::infinity();
    gc2::Code c_nan_m = w.apply(req(a, b, 1, nan));
    gc2::Code c_inf_u = w.apply(req(a, b, 2, 1.0, 0.0, inf));
    gc2::Code c_neg = w.apply(req(a, b, 3, -1.0));
    gc2::Code c_full = w.apply(req(a, b, 4, 10.0));             // mass == holder mass
    gc2::Code c_over = w.apply(req(a, b, 5, 10.0000000001));
    gc2::Code c_zero = w.apply(req(a, b, 6, 0.0));              // zero-mass transfer: allowed, no change
    const double m_after_zero = w.entity(a)->state.mass_kg;
    const uint64_t rev_after_zero = w.entity(a)->revision;
    const double tiny = std::nextafter(10.0, 0.0);              // largest double < 10
    gc2::Code c_tiny = w.apply(req(a, b, 7, tiny));             // leaves a tiny positive mass
    const double m_left = w.entity(a)->state.mass_kg;
    gc2::Code c_nan_ex = w.exchange(ex(a, 8, nan, gc2::ExchangeChannel::heat_in));
    gc2::Code c_inf_ex = w.exchange(ex(a, 9, inf, gc2::ExchangeChannel::heat_in));
    gc2::Code c_zero_ex = w.exchange(ex(a, 10, 0.0, gc2::ExchangeChannel::heat_in));
    const bool no_zero_holder = w.entity(a)->state.mass_kg > 0.0 && w.entity(b)->state.mass_kg > 0.0;
    const bool ok = c_nan_m == gc2::Code::nonfinite && c_inf_u == gc2::Code::nonfinite &&
                    c_neg == gc2::Code::negative_mass && c_full == gc2::Code::transfer_exceeds_mass &&
                    c_over == gc2::Code::transfer_exceeds_mass && c_zero == gc2::Code::ok &&
                    m_after_zero == 10.0 && rev_after_zero == 2 && c_tiny == gc2::Code::ok &&
                    m_left > 0.0 && m_left < 1e-9 && c_nan_ex == gc2::Code::nonfinite &&
                    c_inf_ex == gc2::Code::nonfinite && c_zero_ex == gc2::Code::refused_atomic &&
                    no_zero_holder && ledger_ok(w);
    rec("M08", "boundaries: NaN/Inf refused, negative mass refused, mass==holder refused, zero-mass ok, nextafter leaves >0", ok,
        "nan=" + cn(c_nan_m) + " inf=" + cn(c_inf_u) + " neg=" + cn(c_neg) + " full=" + cn(c_full) +
        " zero=" + cn(c_zero) + " tiny=" + cn(c_tiny) + " m_left=" + d2(m_left) +
        " ex0=" + cn(c_zero_ex));
}

// M09 — seeded mixed sequence: channel ledger equals a long-double oracle
static void m09() {
    std::mt19937_64 rng(0xC0FFEE01ULL);
    std::uniform_real_distribution<double> u01(0.0, 1.0);
    gc2::World w(1, 64);
    uct::Mat3 I9; I9.m[0][0] = I9.m[1][1] = I9.m[2][2] = 1.0;
    uct::State S9 = mk(50.0, {}, {1, 0, 0}, 1000.0, 2.0); S9.inertia_kgm2 = I9;
    uct::State D9 = mk(40.0, {0, 0, 1}, {-1, 0, 0}, 800.0, -1.0); D9.inertia_kgm2 = I9;
    const uint64_t a = w.create(S9), b = w.create(D9);
    w.mark_ledger_baseline();
    long double delta_closed = 0.0L, delta_outflow = 0.0L;
    const double E0 = w.closed_energy();
    const double O0 = w.channels().outflow();
    const gc2::ExchangeChannel chs[6] = {gc2::ExchangeChannel::heat_in, gc2::ExchangeChannel::heat_out,
        gc2::ExchangeChannel::radiation, gc2::ExchangeChannel::chemical, gc2::ExchangeChannel::field,
        gc2::ExchangeChannel::work_ext};
    int okc = 0;
    for (int i = 0; i < 2000; ++i) {
        if (u01(rng) < 0.5) {
            const uint64_t s = (u01(rng) < 0.5) ? a : b, d = (s == a) ? b : a;
            const double m = 0.01 + 0.5 * u01(rng);
            const gc2::Code c = w.apply(req(s, d, (uint64_t)(i + 1), m, 0.01 * (u01(rng) - 0.5),
                                             1.0 * (u01(rng) - 0.5)));
            if (c == gc2::Code::ok) ++okc;
        } else {
            const double e = (2.0 * u01(rng) - 1.0) * 10.0;
            const gc2::ExchangeChannel ch = chs[(size_t)(u01(rng) * 6.0) % 6];
            const gc2::Code c = w.exchange(ex((u01(rng) < 0.5) ? a : b, (uint64_t)(i + 1), e, ch));
            if (c == gc2::Code::ok) { ++okc; delta_closed += (long double)e; delta_outflow -= (long double)e; }
        }
    }
    const long double got_closed = (long double)w.closed_energy() - (long double)E0;
    const long double got_out = (long double)w.channels().outflow() - (long double)O0;
    // a transfer books dke to kinetic_J: closed changes by -dke, outflow by +dke (dpe = 0 here)
    const long double kin = (long double)w.channels().kinetic_J;
    const long double exp_closed = delta_closed - kin;
    const long double exp_out = delta_outflow + kin + (long double)w.channels().gravity_J;
    const long double scale = std::max((long double)1.0, std::fabs((long double)E0) + std::fabs((long double)O0));
    const bool ok = okc > 1500 && std::fabs(got_closed - exp_closed) <= 1e-9L * scale &&
                    std::fabs(got_out - exp_out) <= 1e-9L * scale &&
                    std::fabs((got_closed + got_out)) <= 1e-9L * scale && ledger_ok(w);
    rec("M09", "seeded 2000 mixed ops: d(closed) and d(outflow) match a long-double oracle, sum 0", ok,
        "ok=" + std::to_string(okc) + " d_closed=" + d2((double)got_closed) +
        " oracle=" + d2((double)exp_closed) + " kinetic=" + d2(w.channels().kinetic_J) +
        " residual=" + d2(w.ledger_residual()));
}

// M10 — create() is world construction: it adds matter/energy outside the channel ledger
static void m10() {
    gc2::World w(1, 16);
    const uint64_t a = w.create(mk(10.0, {}, {}, 1000.0));
    w.mark_ledger_baseline();
    const double r0 = w.ledger_residual();
    const uint64_t b = w.create(mk(5.0, {}, {}, 500.0));
    const double r1 = w.ledger_residual();
    w.mark_ledger_baseline();
    const double r2 = w.ledger_residual();
    // documented semantics: create() injects U=500 without a channel (residual grows by 500),
    // and re-baselining after construction restores the invariant. Not a transfer, not hidden:
    // it is reported as a ledger boundary (LIMITATIONS 01_TRANSACTIONS).
    const bool ok = r0 == 0.0 && std::abs(r1 - 500.0) < 1e-9 && r2 == 0.0 && b != a;
    rec("M10", "create() is world construction: adds U without a channel (residual +500); re-baseline restores 0", ok,
        "r_before=" + d2(r0) + " r_after_create=" + d2(r1) + " r_after_rebaseline=" + d2(r2));
}

static void write_map(const std::string& path, const std::string& tests_json) {
    if (path.empty()) return;
    std::ofstream f(path);
    f << "{\n"
      << " \"suite\": \"GRAND-CONVERGENCE-HAIKU-1/01-channels-map\",\n"
      << " \"source\": \"SOURCE/gc2.hpp :: struct Channels (12 fields), uct.hpp, thermo_cycle.hpp, em_core.hpp, CONSERVATION-CONTRACT.md\",\n"
      << " \"energy_forms\": {\n"
      << "  \"internal_U\": \"State::internal_energy_J (J) — extensive holder internal energy\",\n"
      << "  \"kinetic_KE\": \"uct::derive().kinetic_J (J) — orbital + spin, derived from P, L, I\",\n"
      << "  \"potential_PE\": \"g * sum(m_i z_i) (J) — only when use_gravity is on\",\n"
      << "  \"chemical\": \"boundary label chemical_J; the energy is stored in U (no separate chemical state)\",\n"
      << "  \"electrical\": \"charge_C is a conserved quantity, NOT an energy; no electrostatic state in uct/gc2 (em_core has its own charge-set energy, not connected)\",\n"
      << "  \"external_work\": \"work_ext_J (J) — work ON the world, sign + in (CONSERVATION-CONTRACT §3)\"\n"
      << " },\n"
      << " \"channels\": [\n"
      << "  {\"n\":1,\"field\":\"work_ext_J\",\"kind\":\"energy\",\"writer\":\"World::exchange(work_ext)\",\"sign_in_outflow\":\"-\",\"physical_meaning\":\"external mechanical work ON the world (+ in)\",\"test\":\"M04\"},\n"
      << "  {\"n\":2,\"field\":\"heat_in_J\",\"kind\":\"energy\",\"writer\":\"World::exchange(heat_in)\",\"sign_in_outflow\":\"-\",\"physical_meaning\":\"heat delivered by a declared source\",\"test\":\"M04\"},\n"
      << "  {\"n\":3,\"field\":\"heat_out_J\",\"kind\":\"energy\",\"writer\":\"World::exchange(heat_out)\",\"sign_in_outflow\":\"+\",\"physical_meaning\":\"heat removed to a declared sink\",\"test\":\"M04\"},\n"
      << "  {\"n\":4,\"field\":\"radiation_J\",\"kind\":\"energy\",\"writer\":\"World::exchange(radiation)\",\"sign_in_outflow\":\"-\",\"physical_meaning\":\"net radiative exchange with the environment (signed)\",\"test\":\"M04\"},\n"
      << "  {\"n\":5,\"field\":\"chemical_J\",\"kind\":\"energy\",\"writer\":\"World::exchange(chemical)\",\"sign_in_outflow\":\"-\",\"physical_meaning\":\"stored chemical energy change (signed label; energy lives in U)\",\"test\":\"M04\"},\n"
      << "  {\"n\":6,\"field\":\"field_J\",\"kind\":\"energy\",\"writer\":\"World::exchange(field)\",\"sign_in_outflow\":\"-\",\"physical_meaning\":\"field (electromagnetic) energy exchange (signed label)\",\"test\":\"M04\"},\n"
      << "  {\"n\":7,\"field\":\"destruction_J\",\"kind\":\"energy\",\"writer\":\"World::destroy\",\"sign_in_outflow\":\"+\",\"physical_meaning\":\"U+KE of a destroyed holder (fracture/dissipation)\",\"test\":\"M06\"},\n"
      << "  {\"n\":8,\"field\":\"gravity_J\",\"kind\":\"energy\",\"writer\":\"World::destroy (PE); transfer dpe (0 for uniform removal)\",\"sign_in_outflow\":\"+\",\"physical_meaning\":\"work against gravity: PE removed with destroyed matter; transfer COM merge conserves m*z so dpe=0\",\"test\":\"M03,M06\"},\n"
      << "  {\"n\":9,\"field\":\"kinetic_J\",\"kind\":\"energy\",\"writer\":\"transfer commit (dke = KE_before - KE_after)\",\"sign_in_outflow\":\"+\",\"physical_meaning\":\"kinetic-energy defect of a mass transfer (dissipation/absorption)\",\"test\":\"M03\"},\n"
      << "  {\"n\":10,\"field\":\"destroyed_energy_J\",\"kind\":\"audit\",\"writer\":\"World::destroy\",\"sign_in_outflow\":\"(mirror of destruction_J + gravity_J; not summed)\",\"physical_meaning\":\"U+KE+PE of a destroyed holder (audit mirror, avoids double count)\",\"test\":\"M06\"},\n"
      << "  {\"n\":11,\"field\":\"destroyed_mass_kg\",\"kind\":\"audit\",\"writer\":\"World::destroy\",\"sign_in_outflow\":\"(not energy)\",\"physical_meaning\":\"matter that left the world through destroy()\",\"test\":\"M06\"},\n"
      << "  {\"n\":12,\"field\":\"destroyed_charge_C\",\"kind\":\"audit\",\"writer\":\"World::destroy\",\"sign_in_outflow\":\"(not energy)\",\"physical_meaning\":\"charge that left the world through destroy()\",\"test\":\"M06\"}\n"
      << " ],\n"
      << " \"boundary_channels_written_by\": \"World::exchange (6 of 12): work_ext, heat_in, heat_out, radiation, chemical, field\",\n"
      << " \"internal_channels_written_by\": \"transfer commit: kinetic_J, gravity_J(dpe); destroy: destruction_J, gravity_J(PE), destroyed_energy_J, destroyed_mass_kg, destroyed_charge_C\",\n"
      << " \"no_fictitious_heat\": \"internal transfers/destroys never write the six boundary channels (M05)\",\n"
      << " \"remaining_six\": \"7 destruction_J, 8 gravity_J, 9 kinetic_J, 10 destroyed_energy_J, 11 destroyed_mass_kg, 12 destroyed_charge_C — connected only where a physical writer exists (transfer/destroy); 10-12 are audit fields, not energy channels\",\n"
      << " \"tests\": " << (tests_json.empty() ? "null" : tests_json) << "\n"
      << "}\n";
}

int main(int argc, char** argv) {
    const std::string out = (argc > 1) ? argv[1] : "";
    const std::string map_path = (argc > 2) ? argv[2] : "";
    m01(); m02(); m03(); m04(); m05(); m06(); m07(); m08(); m09(); m10();
    std::printf("\nTOTAL %d: PASS %d FAIL %d\n", g_pass + g_fail, g_pass, g_fail);
    std::string tests_json;
    if (!out.empty()) {
        std::ofstream f(out);
        f << "{\n \"suite\": \"GRAND-CONVERGENCE-HAIKU-1/channels_tests (01_TRANSACTIONS)\",\n \"pass\": "
          << g_pass << ",\n \"fail\": " << g_fail << ",\n \"tests\": [\n";
        for (size_t i = 0; i < g_rows.size(); ++i)
            f << "  {\"id\": \"" << g_rows[i].id << "\", \"name\": \"" << g_rows[i].name
              << "\", \"verdict\": \"" << g_rows[i].verdict << "\", \"detail\": \"" << g_rows[i].detail
              << "\"}" << (i + 1 < g_rows.size() ? "," : "") << "\n";
        f << " ]\n}\n";
    }
    tests_json = "{\"pass\":" + std::to_string(g_pass) + ",\"fail\":" + std::to_string(g_fail) + "}";
    write_map(map_path, tests_json);
    return g_fail == 0 ? 0 : 1;
}
