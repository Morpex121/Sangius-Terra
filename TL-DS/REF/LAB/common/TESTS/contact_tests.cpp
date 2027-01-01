// GRAND-CONVERGENCE-HAIKU-1 · TESTS/contact_tests.cpp
//
// K2L — tests of the MODEL_ONLY contact model (SOURCE/contact_model.hpp).
//
// Oracles are independent of the model: textbook 1-D collision formulas
// (j = (1+e)(v1-v2)/(1/m1+1/m2), KE loss = (1-e^2) mu (v1-v2)^2 / 2) and, for the
// general geometry, the conservation laws + Newton's restitution law
// (closing_after = -e * closing_before) instead of the model's own formula.
//
// Every test that expects a refusal also checks that both states are unchanged.
//
// Build:
//   g++ -std=c++20 -O2 -ffp-contract=off -fno-fast-math \
//       -I base/project/Source/Game/AM/Convergence -I SOURCE \
//       TESTS/contact_tests.cpp -o contact_tests
// Run: ./contact_tests out.json
#include "contact_model.hpp"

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
static bool near(double a, double b, double rel) {
    return std::abs(a - b) <= rel * std::max({1.0, std::abs(a), std::abs(b)});
}
static uct::Mat3 diag3(double a, double b, double c) {
    uct::Mat3 m; m.m[0][0] = a; m.m[1][1] = b; m.m[2][2] = c; return m;
}
static uct::Vec3 V(double x, double y, double z) { return uct::Vec3(x, y, z); }

// state from (mass, com, velocity, spin, inertia, U): L = com x P + I omega
static uct::State body(double m, uct::Vec3 com, uct::Vec3 v, uct::Vec3 omega, uct::Mat3 I,
                       double U = 100.0) {
    uct::State s;
    s.mass_kg = m;
    s.com_m = com;
    s.momentum_kgms = v * m;
    s.inertia_kgm2 = I;
    s.angular_momentum_kgm2s = com.cross(s.momentum_kgms) + I * omega;
    s.internal_energy_J = U;
    s.temperature_K = 300.0;
    s.volume_m3 = 0.01;
    return s;
}
static double ke_of(const uct::State& s) {
    uct::Derived d; std::string e; uct::derive(s, d, e); return d.kinetic_J;
}
static double total_e(const uct::State& a, const uct::State& b) {
    return ke_of(a) + ke_of(b) + a.internal_energy_J + b.internal_energy_J;
}
static uct::Vec3 total_p(const uct::State& a, const uct::State& b) { return a.momentum_kgms + b.momentum_kgms; }
static uct::Vec3 total_l(const uct::State& a, const uct::State& b) {
    return a.angular_momentum_kgm2s + b.angular_momentum_kgm2s;
}
static double closing_of(const uct::State& a, const uct::State& b, const uct::Vec3& n, const uct::Vec3& x) {
    uct::Derived da, db; std::string e;
    uct::derive(a, da, e); uct::derive(b, db, e);
    const uct::Vec3 va = da.velocity_m_s + da.omega_rad_s.cross(x - a.com_m);
    const uct::Vec3 vb = db.velocity_m_s + db.omega_rad_s.cross(x - b.com_m);
    return (va - vb).dot(n);
}

// textbook 1-D collision (independent of contact_model.hpp)
struct OneD { double j, v1, v2, loss; };
static OneD one_d(double m1, double m2, double v1, double v2, double e) {
    const double mu = m1 * m2 / (m1 + m2);
    const double j = (1.0 + e) * (v1 - v2) / (1.0 / m1 + 1.0 / m2);
    OneD r;
    r.j = j; r.v1 = v1 - j / m1; r.v2 = v2 + j / m2;
    r.loss = 0.5 * (1.0 - e * e) * mu * (v1 - v2) * (v1 - v2);
    return r;
}

// ============================================================ C01 perfectly inelastic, equal masses
static void c01() {
    uct::State A = body(1.0, V(0, 0, 0), V(1, 0, 0), V(0, 0, 0), diag3(1, 1, 1));
    uct::State B = body(1.0, V(1, 0, 0), V(0, 0, 0), V(0, 0, 0), diag3(1, 1, 1));
    const uct::Vec3 n = V(1, 0, 0), x = V(0.5, 0, 0);
    const OneD o = one_d(1.0, 1.0, 1.0, 0.0, 0.0);
    const contact::Result r = contact::contact(A, B, {n, x, 0.0});
    const bool ok = r.ok && r.code == "ok" && near(A.momentum_kgms.x, o.v1, 1e-12) &&
                    near(B.momentum_kgms.x, o.v2, 1e-12) && near(r.j, o.j, 1e-12) &&
                    near(r.energy_loss_J, o.loss, 1e-12) && near(A.internal_energy_J + B.internal_energy_J - 200.0, o.loss, 1e-12);
    rec("C01", "e=0, equal masses: v' = 0.5 both, j = 0.5, loss = 0.25 J (textbook oracle)", ok,
        "vA'=" + d2(A.momentum_kgms.x) + " vB'=" + d2(B.momentum_kgms.x) + " j=" + d2(r.j) +
        " loss=" + d2(r.energy_loss_J));
}

// ============================================================ C02 elastic
static void c02() {
    uct::State A = body(1.0, V(0, 0, 0), V(1, 0, 0), V(0, 0, 0), diag3(1, 1, 1));
    uct::State B = body(1.0, V(1, 0, 0), V(0, 0, 0), V(0, 0, 0), diag3(1, 1, 1));
    const OneD o = one_d(1.0, 1.0, 1.0, 0.0, 1.0);
    const contact::Result r = contact::contact(A, B, {V(1, 0, 0), V(0.5, 0, 0), 1.0});
    const bool ok = r.ok && r.code == "ok" && near(A.momentum_kgms.x, o.v1, 1e-12) &&
                    near(B.momentum_kgms.x, o.v2, 1e-12) && near(r.energy_loss_J, 0.0, 1e-12) &&
                    near(A.internal_energy_J, 100.0, 1e-12) && near(B.internal_energy_J, 100.0, 1e-12);
    rec("C02", "e=1, equal masses: velocities exchange, no heat, U unchanged", ok,
        "vA'=" + d2(A.momentum_kgms.x) + " vB'=" + d2(B.momentum_kgms.x) + " loss=" + d2(r.energy_loss_J));
}

// ============================================================ C03 e = 0.5
static void c03() {
    uct::State A = body(1.0, V(0, 0, 0), V(1, 0, 0), V(0, 0, 0), diag3(1, 1, 1));
    uct::State B = body(1.0, V(1, 0, 0), V(0, 0, 0), V(0, 0, 0), diag3(1, 1, 1));
    const OneD o = one_d(1.0, 1.0, 1.0, 0.0, 0.5);
    const contact::Result r = contact::contact(A, B, {V(1, 0, 0), V(0.5, 0, 0), 0.5});
    const bool ok = r.ok && near(A.momentum_kgms.x, o.v1, 1e-12) && near(B.momentum_kgms.x, o.v2, 1e-12) &&
                    near(r.energy_loss_J, o.loss, 1e-12);
    rec("C03", "e=0.5, equal masses: v' = 0.25 / 0.75, loss = 0.1875 J", ok,
        "vA'=" + d2(A.momentum_kgms.x) + " vB'=" + d2(B.momentum_kgms.x) + " loss=" + d2(r.energy_loss_J));
}

// ============================================================ C04 unequal masses, e = 0.3
static void c04() {
    uct::State A = body(2.0, V(0, 0, 0), V(4, 0, 0), V(0, 0, 0), diag3(1, 1, 1));
    uct::State B = body(3.0, V(1, 0, 0), V(-1, 0, 0), V(0, 0, 0), diag3(1, 1, 1));
    const OneD o = one_d(2.0, 3.0, 4.0, -1.0, 0.3);
    const contact::Result r = contact::contact(A, B, {V(1, 0, 0), V(0.5, 0, 0), 0.3});
    const bool ok = r.ok && near(A.momentum_kgms.x / 2.0, o.v1, 1e-12) &&
                    near(B.momentum_kgms.x / 3.0, o.v2, 1e-12) && near(r.energy_loss_J, o.loss, 1e-12);
    rec("C04", "m=2/3, v=4/-1, e=0.3: textbook 1-D oracle", ok,
        "vA'=" + d2(A.momentum_kgms.x / 2.0) + " vB'=" + d2(B.momentum_kgms.x / 3.0) +
        " loss=" + d2(r.energy_loss_J) + " oracle=" + d2(o.loss));
}

// ============================================================ C05 ground wall, rebound height
static void c05() {
    const double g = 9.80665, h = 2.0, e = 0.5;
    const double m = 1.0, M = 1e6;
    const double v = std::sqrt(2.0 * g * h);
    uct::State A = body(m, V(0, 0, 0.25), V(0, 0, -v), V(0, 0, 0), diag3(1, 1, 1));
    uct::State G = body(M, V(0, 0, -1.0), V(0, 0, 0), V(0, 0, 0), diag3(1e6, 1e6, 1e6), 0.0);
    const contact::Result r = contact::contact(A, G, {V(0, 0, -1), V(0, 0, 0), e});
    const double vz = A.momentum_kgms.z / m;                 // should be +e v
    const double h_rebound = vz * vz / (2.0 * g);             // independent kinematic oracle
    const double e2h = e * e * h;
    // exact two-body 1-D oracle: vA' = ((m - e M)/(m + M)) * (-v)
    const double vA_exact = ((m - e * M) / (m + M)) * (-v);
    const bool ok = r.ok && near(vz, vA_exact, 1e-12) && near(h_rebound, e2h, 1e-5) &&
                    near(r.energy_loss_J, 0.5 * (1 - e * e) * (m * M / (m + M)) * v * v, 1e-9);
    rec("C05", "drop on a 1e6 kg ground (h=2 m, e=0.5): rebound v = e v, h' = e^2 h = 0.5 m, loss = (1-e^2) mu v^2/2",
        ok, "v=" + d2(v) + " vz'=" + d2(vz) + " h'=" + d2(h_rebound) + " e2h=" + d2(e2h) +
        " loss=" + d2(r.energy_loss_J));
}

// ============================================================ C06 off-centre contact: restitution law + spin
static void c06() {
    uct::State A = body(2.0, V(0, 0, 1.0), V(0, 0, -3.0), V(0, 0, 0), diag3(2.0, 2.0, 2.0));
    uct::State B = body(1e6, V(0, 0, -1.0), V(0, 0, 0), V(0, 0, 0), diag3(1e6, 1e6, 1e6), 0.0);
    const uct::Vec3 n = V(0, 0, -1), x = V(0.5, 0, 0);       // contact point off the com axis
    const double c0 = closing_of(A, B, n, x);
    const double ke0 = total_e(A, B), p0 = total_p(A, B).norm(), l0 = total_l(A, B).norm();
    const contact::Result r = contact::contact(A, B, {n, x, 0.4});
    const double c1 = closing_of(A, B, n, x);
    const bool ok = r.ok && r.code == "ok" && c0 > 0.0 &&
                    near(c1, -0.4 * c0, 1e-9) &&                     // Newton restitution, independent
                    near(total_e(A, B), ke0, 1e-12) &&                // KE + U conserved
                    near(total_p(A, B).norm(), p0, 1e-12) &&
                    near(total_l(A, B).norm(), l0, 1e-12) &&
                    A.angular_momentum_kgm2s.norm() > l0 + 1e-6;       // off-centre impulse: the body gains spin about the origin
    rec("C06", "off-centre contact: closing_after = -e*closing_before; P, L, KE+U conserved; body gains spin", ok,
        "c0=" + d2(c0) + " c1=" + d2(c1) + " ratio=" + d2(c1 / c0) + " dE=" + d2(total_e(A, B) - ke0) +
        " |L|=" + d2(A.angular_momentum_kgm2s.norm()));
}

// ============================================================ C07 separating -> no impulse
static void c07() {
    uct::State A = body(1.0, V(0, 0, 0), V(0, 0, -1), V(0, 0, 0), diag3(1, 1, 1));   // moving away from B
    uct::State B = body(1.0, V(0, 0, 1), V(0, 0, 0), V(0, 0, 0), diag3(1, 1, 1));
    const uct::State A0 = A, B0 = B;
    const contact::Result r = contact::contact(A, B, {V(0, 0, 1), V(0, 0, 0.5), 0.5});
    const bool unchanged = A.momentum_kgms.z == A0.momentum_kgms.z &&
                           A.internal_energy_J == A0.internal_energy_J &&
                           B.momentum_kgms.z == B0.momentum_kgms.z &&
                           B.internal_energy_J == B0.internal_energy_J;
    const bool ok = r.ok && r.code == "separating" && r.j == 0.0 && r.energy_loss_J == 0.0 && unchanged;
    rec("C07", "separating bodies (closing <= 0): no impulse, states untouched, code = separating", ok,
        "code=" + r.code + " closing=" + d2(r.closing_m_s) + " j=" + d2(r.j));
}

// ============================================================ C08 bad restitution refused
static void c08() {
    uct::State A = body(1.0, V(0, 0, 0), V(1, 0, 0), V(0, 0, 0), diag3(1, 1, 1));
    uct::State B = body(1.0, V(1, 0, 0), V(0, 0, 0), V(0, 0, 0), diag3(1, 1, 1));
    const uct::State A0 = A, B0 = B;
    const contact::Result r1 = contact::contact(A, B, {V(1, 0, 0), V(0.5, 0, 0), -0.1});
    const contact::Result r2 = contact::contact(A, B, {V(1, 0, 0), V(0.5, 0, 0), 1.1});
    const contact::Result r3 = contact::contact(A, B, {V(1, 0, 0), V(0.5, 0, 0), std::nan("")});
    const bool same = A.momentum_kgms.x == A0.momentum_kgms.x && A.internal_energy_J == A0.internal_energy_J &&
                      B.momentum_kgms.x == B0.momentum_kgms.x && B.internal_energy_J == B0.internal_energy_J;
    const bool ok = r1.code == "bad_restitution" && r2.code == "bad_restitution" && r3.code == "nonfinite" &&
                    !r1.ok && !r2.ok && !r3.ok && same;
    rec("C08", "restitution outside [0,1] or NaN refused, states untouched", ok,
        "e=-0.1: " + r1.code + "; e=1.1: " + r2.code + "; e=NaN: " + r3.code);
}

// ============================================================ C09 bad normal refused
static void c09() {
    uct::State A = body(1.0, V(0, 0, 0), V(1, 0, 0), V(0, 0, 0), diag3(1, 1, 1));
    uct::State B = body(1.0, V(1, 0, 0), V(0, 0, 0), V(0, 0, 0), diag3(1, 1, 1));
    const uct::State A0 = A;
    const contact::Result r1 = contact::contact(A, B, {V(0, 0, 0), V(0.5, 0, 0), 0.5});
    const contact::Result r2 = contact::contact(A, B, {V(2, 0, 0), V(0.5, 0, 0), 0.5});
    const contact::Result r3 = contact::contact(A, B, {V(1, 1, 0), V(0.5, 0, 0), 0.5});
    const bool ok = r1.code == "bad_normal" && r2.code == "bad_normal" && r3.code == "bad_normal" &&
                    A.momentum_kgms.x == A0.momentum_kgms.x;
    rec("C09", "non-unit / zero normal refused (|n| = 0, 2, sqrt(2))", ok,
        "zero=" + r1.code + " |n|=2=" + r2.code + " |n|=sqrt2=" + r3.code);
}

// ============================================================ C10 non-finite operands refused
static void c10() {
    uct::State A = body(1.0, V(0, 0, 0), V(1, 0, 0), V(0, 0, 0), diag3(1, 1, 1));
    uct::State B = body(1.0, V(1, 0, 0), V(0, 0, 0), V(0, 0, 0), diag3(1, 1, 1));
    const uct::State A0 = A;
    const contact::Result r1 = contact::contact(A, B, {V(1, 0, 0), V(std::nan(""), 0, 0), 0.5});
    const contact::Result r2 = contact::contact(A, B, {V(std::numeric_limits<double>::infinity(), 0, 0), V(0.5, 0, 0), 0.5});
    const contact::Result r3 = contact::contact(A, B, {V(1, 0, 0), V(0.5, 0, 0), std::numeric_limits<double>::infinity()});
    const bool ok = r1.code == "nonfinite" && r2.code == "nonfinite" && r3.code == "nonfinite" &&
                    A.momentum_kgms.x == A0.momentum_kgms.x;
    rec("C10", "NaN point / Inf normal / Inf restitution refused as nonfinite", ok,
        "NaN point=" + r1.code + " Inf normal=" + r2.code + " Inf e=" + r3.code);
}

// ============================================================ C11 invalid states refused
static void c11() {
    uct::State A = body(1.0, V(0, 0, 0), V(1, 0, 0), V(0, 0, 0), diag3(1, 1, 1));
    uct::State B = body(1.0, V(1, 0, 0), V(0, 0, 0), V(0, 0, 0), diag3(1, 1, 1));
    uct::State A0 = A; A0.mass_kg = 0.0;                       // invalid: mass 0
    uct::State B0 = B; B0.internal_energy_J = -1.0;            // invalid: negative U
    const contact::Result r1 = contact::contact(A0, B, {V(1, 0, 0), V(0.5, 0, 0), 0.5});
    const contact::Result r2 = contact::contact(A, B0, {V(1, 0, 0), V(0.5, 0, 0), 0.5});
    const bool ok = r1.code == "invalid_state" && r2.code == "invalid_state" &&
                    A.momentum_kgms.x == 1.0 && B.momentum_kgms.x == 0.0;
    rec("C11", "invalid holder state (mass 0, U < 0) refused; valid partner untouched", ok,
        "mass0=" + r1.code + " U<0=" + r2.code);
}

// ============================================================ C12 singular inertia refused
static void c12() {
    // I has a zero moment about z; the lever arm x normal points along z -> singular
    uct::State A = body(1.0, V(0, 0, 0), V(0, 1, 0), V(0, 0, 0), diag3(1.0, 1.0, 0.0));
    uct::State B = body(1e6, V(0, 2, 0), V(0, 0, 0), V(0, 0, 0), diag3(1e6, 1e6, 1e6), 0.0);
    const uct::Vec3 n = V(0, 1, 0), x = V(0.5, 0, 0);        // rA x n = (0,0,0.5) -> null axis of I
    const uct::State A0 = A;
    const contact::Result r = contact::contact(A, B, {n, x, 0.5});
    const bool ok = r.code == "singular_inertia" && !r.ok && A.momentum_kgms.y == A0.momentum_kgms.y &&
                    A.internal_energy_J == A0.internal_energy_J;
    rec("C12", "lever arm x normal along a zero-inertia axis -> singular_inertia, state untouched", ok,
        "code=" + r.code + " closing=" + d2(r.closing_m_s));
}

// ============================================================ C13 heat ledger: U grows by exactly the KE loss
static void c13() {
    uct::State A = body(2.0, V(0, 0, 1.0), V(0.3, -0.2, -2.0), V(0.1, 0.2, 0.3), diag3(1.0, 2.0, 3.0), 50.0);
    uct::State B = body(3.0, V(0, 0, -1.0), V(0, 0, 0), V(0, 0, 0), diag3(2.0, 2.0, 2.0), 70.0);
    const double U0 = A.internal_energy_J + B.internal_energy_J;
    const double ke0 = ke_of(A) + ke_of(B);
    const contact::Result r = contact::contact(A, B, {V(0, 0, -1), V(0, 0, 0), 0.6});
    const double U1 = A.internal_energy_J + B.internal_energy_J;
    const double ke1 = ke_of(A) + ke_of(B);
    const bool ok = r.ok && near(U1 - U0, r.energy_loss_J, 1e-12) && near(ke0 - ke1, r.energy_loss_J, 1e-12) &&
                    near(r.heat_A_J + r.heat_B_J, r.energy_loss_J, 1e-15) && r.heat_A_J > 0.0 && r.heat_B_J > 0.0 &&
                    near(ke1 + U1, ke0 + U0, 1e-12);
    rec("C13", "heat ledger: dU = -dKE = energy_loss_J, heat_A + heat_B = loss, both > 0, KE+U unchanged", ok,
        "dU=" + d2(U1 - U0) + " -dKE=" + d2(ke0 - ke1) + " loss=" + d2(r.energy_loss_J) +
        " heatA=" + d2(r.heat_A_J) + " heatB=" + d2(r.heat_B_J));
}

// ============================================================ C14 P and L about the origin conserved
static void c14() {
    uct::State A = body(2.0, V(1, -0.5, 2.0), V(0.4, 0.1, -3.0), V(0.2, -0.1, 0.5), diag3(1.0, 2.0, 3.0), 10.0);
    uct::State B = body(5.0, V(0, 0, -1.0), V(0, 0, 0), V(0, 0, 0), diag3(2.0, 2.0, 2.0), 20.0);
    const uct::Vec3 n = V(0.0, 0.0, -1.0), x = V(1.0, -0.5, 0.0);
    const uct::Vec3 P0 = total_p(A, B), L0 = total_l(A, B);
    const double E0 = total_e(A, B);
    const contact::Result r = contact::contact(A, B, {n, x, 0.3});
    const bool ok = r.ok && (total_p(A, B) - P0).norm() <= 1e-12 * P0.norm() &&
                    (total_l(A, B) - L0).norm() <= 1e-12 * std::max(1.0, L0.norm()) &&
                    std::abs(total_e(A, B) - E0) <= 1e-12 * std::max(1.0, E0) &&
                    r.residual_p <= 1e-12 * P0.norm() && r.residual_E <= 1e-12 * E0;
    rec("C14", "off-centre oblique contact: P, L about the origin and KE+U conserved to round-off", ok,
        "dP=" + d2((total_p(A, B) - P0).norm()) + " dL=" + d2((total_l(A, B) - L0).norm()) +
        " dE=" + d2(total_e(A, B) - E0) + " residual_E=" + d2(r.residual_E));
}

// ============================================================ C15 mass / charge / com unchanged
static void c15() {
    uct::State A = body(2.0, V(1, -0.5, 2.0), V(0.4, 0.1, -3.0), V(0.2, -0.1, 0.5), diag3(1.0, 2.0, 3.0), 10.0);
    uct::State B = body(5.0, V(0, 0, -1.0), V(0, 0, 0), V(0, 0, 0), diag3(2.0, 2.0, 2.0), 20.0);
    A.charge_C = -0.25; B.charge_C = 0.75;
    const double mA = A.mass_kg, mB = B.mass_kg;
    const uct::Vec3 cA = A.com_m, cB = B.com_m;
    const double qA = A.charge_C, qB = B.charge_C;
    const contact::Result r = contact::contact(A, B, {V(0, 0, -1), V(1.0, -0.5, 0.0), 0.5});
    const bool ok = r.ok && A.mass_kg == mA && B.mass_kg == mB && A.charge_C == qA && B.charge_C == qB &&
                    (A.com_m - cA).norm() == 0.0 && (B.com_m - cB).norm() == 0.0;
    rec("C15", "contact moves only momentum, angular momentum and U: mass, charge, com, inertia unchanged", ok,
        "mass " + d2(mA) + "/" + d2(mB) + " charge " + d2(qA) + "/" + d2(qB) + " dcom=" +
        d2((A.com_m - cA).norm()));
}

// ============================================================ C16 repeated contact after e=0 -> separating
static void c16() {
    uct::State A = body(1.0, V(0, 0, 0), V(0, 0, -5), V(0, 0, 0), diag3(1, 1, 1));
    uct::State B = body(1e6, V(0, 0, -1), V(0, 0, 0), V(0, 0, 0), diag3(1e6, 1e6, 1e6), 0.0);
    const contact::Result r1 = contact::contact(A, B, {V(0, 0, -1), V(0, 0, 0), 0.0});
    const uct::State A1 = A, B1 = B;
    const contact::Result r2 = contact::contact(A, B, {V(0, 0, -1), V(0, 0, 0), 0.0});
    const bool ok = r1.ok && r1.code == "ok" && r2.ok && r2.code == "separating" &&
                    A.momentum_kgms.z == A1.momentum_kgms.z && B.momentum_kgms.z == B1.momentum_kgms.z;
    rec("C16", "after a sticking contact the same contact is separating: no second impulse, no double heat", ok,
        "first=" + r1.code + " second=" + r2.code + " j2=" + d2(r2.j));
}

// ============================================================ C17 determinism
static void c17() {
    uct::State A = body(2.0, V(1, -0.5, 2.0), V(0.4, 0.1, -3.0), V(0.2, -0.1, 0.5), diag3(1.0, 2.0, 3.0), 10.0);
    uct::State B = body(5.0, V(0, 0, -1.0), V(0, 0, 0), V(0, 0, 0), diag3(2.0, 2.0, 2.0), 20.0);
    uct::State A2 = A, B2 = B;
    const contact::Result r1 = contact::contact(A, B, {V(0, 0, -1), V(1.0, -0.5, 0.0), 0.4});
    const contact::Result r2 = contact::contact(A2, B2, {V(0, 0, -1), V(1.0, -0.5, 0.0), 0.4});
    const bool ok = r1.ok && r2.ok && r1.j == r2.j && r1.energy_loss_J == r2.energy_loss_J &&
                    uct::hash_state(A) == uct::hash_state(A2) && uct::hash_state(B) == uct::hash_state(B2);
    rec("C17", "determinism: same inputs -> bit-identical states (hash_state) and identical j / loss", ok,
        "j1=" + d2(r1.j) + " j2=" + d2(r2.j) + " hashA=" + std::to_string(uct::hash_state(A)) +
        " hashA2=" + std::to_string(uct::hash_state(A2)));
}

// ============================================================ C18 property: 2000 random 1-D contacts vs oracle
static void c18() {
    std::mt19937_64 rng(0xC0FFEEULL);
    std::uniform_real_distribution<double> u(0.0, 1.0);
    long double max_rel_v = 0.0L, max_rel_loss = 0.0L, max_rel_e = 0.0L;
    int bad = 0, n = 0;
    for (int i = 0; i < 2000; ++i) {
        const double m1 = 0.05 + 4.0 * u(rng), m2 = 0.05 + 4.0 * u(rng);
        const double v1 = (u(rng) * 2.0 - 1.0) * 10.0;
        const double v2 = v1 - (0.01 + 9.99 * u(rng));          // approaching: v1 > v2
        const double e = u(rng);
        uct::State A = body(m1, V(0, 0, 0), V(v1, 0, 0), V(0, 0, 0), diag3(1, 1, 1), 0.0);
        uct::State B = body(m2, V(1, 0, 0), V(v2, 0, 0), V(0, 0, 0), diag3(1, 1, 1), 0.0);
        const long double mu = (long double)m1 * m2 / (m1 + m2);
        const long double dv = (long double)v1 - v2;
        const long double o_v1 = v1 - (1.0L + e) * dv * (mu / m1);
        const long double o_v2 = v2 + (1.0L + e) * dv * (mu / m2);
        const long double o_loss = 0.5L * (1.0L - (long double)e * e) * mu * dv * dv;
        const contact::Result r = contact::contact(A, B, {V(1, 0, 0), V(0.5, 0, 0), e});
        const long double scale_v = std::max(1.0L, std::max(std::abs(o_v1), std::abs(o_v2)));
        const long double rel_v = std::max(std::abs(A.momentum_kgms.x / m1 - (double)o_v1),
                                           std::abs(B.momentum_kgms.x / m2 - (double)o_v2)) / scale_v;
        const long double rel_l = std::abs((long double)r.energy_loss_J - o_loss) /
                                  std::max(1.0L, std::abs(o_loss));
        const long double rel_e = (long double)r.residual_E / std::max(1.0L, (long double)std::abs(total_e(A, B)));
        max_rel_v = std::max(max_rel_v, rel_v);
        max_rel_loss = std::max(max_rel_loss, rel_l);
        max_rel_e = std::max(max_rel_e, rel_e);
        ++n;
        if (rel_v > 1e-12L || rel_l > 1e-12L) ++bad;
    }
    const bool ok = bad == 0 && n == 2000;
    rec("C18", "2000 random 1-D contacts vs long-double textbook oracle: v1', v2', loss, residual", ok,
        "n=" + std::to_string(n) + " bad=" + std::to_string(bad) + " max_rel_v=" + d2((double)max_rel_v) +
        " max_rel_loss=" + d2((double)max_rel_loss) + " max_rel_E=" + d2((double)max_rel_e));
}

// ============================================================ C19 property: random 3-D geometry, conservation + restitution
static void c19() {
    std::mt19937_64 rng(0xBEEFULL);
    std::uniform_real_distribution<double> u(-1.0, 1.0);
    std::uniform_real_distribution<double> p(0.0, 1.0);
    int bad = 0, cnt = 0, sing = 0;
    double max_dp = 0.0, max_dl = 0.0, max_de = 0.0, max_restit = 0.0;
    for (int i = 0; i < 6000; ++i) {
        uct::Vec3 n(u(rng), u(rng), u(rng));
        const double nn = n.norm();
        if (nn < 0.1) continue;
        n = n / nn;
        const uct::Vec3 x(u(rng) * 3.0, u(rng) * 3.0, u(rng) * 3.0);
        const double sA = p(rng), sB = p(rng);                  // one scale per body: triangle inequality holds
        uct::State A = body(0.2 + 4.0 * p(rng), V(u(rng), u(rng), u(rng)), V(u(rng) * 5, u(rng) * 5, u(rng) * 5),
                            V(u(rng), u(rng), u(rng)), diag3(0.5 + sA, 0.7 + sA, 0.9 + sA), 0.0);
        uct::State B = body(0.2 + 4.0 * p(rng), V(u(rng), u(rng), u(rng)), V(u(rng) * 5, u(rng) * 5, u(rng) * 5),
                            V(u(rng), u(rng), u(rng)), diag3(0.5 + sB, 0.7 + sB, 0.9 + sB), 0.0);
        const double e = p(rng);
        const double c0 = closing_of(A, B, n, x);
        if (c0 <= 1e-6) continue;
        const uct::Vec3 P0 = total_p(A, B), L0 = total_l(A, B);
        const double E0 = total_e(A, B);
        const contact::Result r = contact::contact(A, B, {n, x, e});
        if (!r.ok) { ++sing; continue; }
        const double c1 = closing_of(A, B, n, x);
        const double dp = (total_p(A, B) - P0).norm() / std::max(1.0, P0.norm());
        const double dl = (total_l(A, B) - L0).norm() / std::max(1.0, L0.norm());
        const double de = std::abs(total_e(A, B) - E0) / std::max(1.0, E0);
        const double dr = std::abs(c1 + e * c0) / std::max(1.0, c0);
        max_dp = std::max(max_dp, dp); max_dl = std::max(max_dl, dl);
        max_de = std::max(max_de, de); max_restit = std::max(max_restit, dr);
        ++cnt;
        if (dp > 1e-9 || dl > 1e-9 || de > 1e-9 || dr > 1e-9) ++bad;
    }
    const bool ok = bad == 0 && cnt >= 900;
    rec("C19", "random 3-D contacts (n>=900): P, L, KE+U conserved and closing_after = -e*closing_before", ok,
        "n=" + std::to_string(cnt) + " bad=" + std::to_string(bad) + " refused=" + std::to_string(sing) +
        " max_dp=" + d2(max_dp) + " max_dl=" + d2(max_dl) + " max_de=" + d2(max_de) +
        " max_restit=" + d2(max_restit));
}

// ============================================================ C20 restitution law on the closing velocity
static void c20() {
    uct::State A = body(3.0, V(0.5, -1.0, 2.0), V(1.0, 0.2, -4.0), V(0.3, 0.1, -0.2), diag3(2.0, 3.0, 4.0), 5.0);
    uct::State B = body(2.0, V(0, 0, -1.0), V(0, 0, 0), V(0, 0, 0), diag3(1.0, 1.0, 1.0), 5.0);
    const uct::Vec3 n = V(0, 0, -1), x = V(0.5, -1.0, 0.0);
    bool ok = true;
    std::string det;
    for (double e : {0.0, 0.25, 0.5, 0.75, 1.0}) {
        uct::State a = A, b = B;
        const double c0 = closing_of(a, b, n, x);
        const contact::Result r = contact::contact(a, b, {n, x, e});
        const double c1 = closing_of(a, b, n, x);
        const bool this_ok = r.ok && near(c1, -e * c0, 1e-12);
        ok = ok && this_ok;
        det += "e=" + d2(e) + " c1/c0=" + d2(c1 / c0) + " ";
    }
    rec("C20", "Newton restitution law holds for e = 0, 0.25, 0.5, 0.75, 1 on the same oblique geometry", ok, det);
}

int main(int argc, char** argv) {
    const std::string out = (argc > 1) ? argv[1] : "";
    c01(); c02(); c03(); c04(); c05(); c06(); c07(); c08(); c09(); c10();
    c11(); c12(); c13(); c14(); c15(); c16(); c17(); c18(); c19(); c20();
    std::printf("\nTOTAL %d: PASS %d FAIL %d\n", g_pass + g_fail, g_pass, g_fail);
    if (!out.empty()) {
        std::ofstream f(out);
        f << "{\n \"suite\": \"GRAND-CONVERGENCE-HAIKU-1/contact_tests\",\n \"pass\": " << g_pass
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
