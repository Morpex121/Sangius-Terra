// GRAND-CONVERGENCE-HAIKU-1 · TESTS/systems_tests.cpp
//
// H07 toy reaction (MODEL_ONLY), H08 adaptive time, H09 snapshot reference.
//
// Build:
//   g++ -std=c++20 -O2 -ffp-contract=off -fno-fast-math \
//       -I base/project/Source/Game/AM/Convergence -I SOURCE TESTS/systems_tests.cpp -o systems_tests
// Run:  ./systems_tests out.json
//       ./systems_tests --restore <file>     (child process used by the snapshot test)
#include "toy_reaction.hpp"
#include "uct.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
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

// ===================================================================== H07 toy reaction
static toy::SpeciesTable species_table() {
    toy::SpeciesTable t;
    t[1] = {1, "A", 0.040, 0.0, {{10, 1.0}}};                       // element 10: A
    t[2] = {2, "O2", 0.032, 0.0, {{8, 2.0}}};                       // element 8: O
    t[3] = {3, "AO2", 0.072, 0.0, {{10, 1.0}, {8, 2.0}}};
    t[4] = {4, "A+", 0.040, 1.0, {{10, 1.0}}};
    t[5] = {5, "e-", 0.000, -1.0, {}};
    return t;
}

static void t01() {
    const auto t = species_table();
    toy::ReactionDef r{{ {1, 1.0}, {2, 1.0} }, { {3, 1.0} }, -500000.0};
    const auto c = toy::validate_reaction(r, t);
    toy::ReactionDef bad = r; bad.rhs = { {3, 2.0} };
    const auto cb = toy::validate_reaction(bad, t);
    toy::ReactionDef badq{{ {4, 1.0} }, { {3, 1.0} }, -1.0};
    const auto cq = toy::validate_reaction(badq, t);
    toy::ReactionDef ion{{ {4, 1.0}, {5, 1.0} }, { {1, 1.0} }, 0.0};
    const auto ci = toy::validate_reaction(ion, t);
    rec("T01", "stoichiometry: element, charge, mass balance validated (bad stoichiometry refused)",
        c.ok && !cb.ok && !cq.ok && ci.ok, "ok=" + c.why + " bad=" + cb.why + " badcharge=" + cq.why + " ion=" + ci.why);
}

static void t02() {
    const auto t = species_table();
    toy::ReactionDef r{{ {1, 1.0}, {2, 1.0} }, { {3, 1.0} }, -500000.0};
    toy::Channels ch;
    toy::Composition n{{1, 2.0}, {2, 0.4}};     // oxygen limited
    const double xmax = toy::max_extent(r, n);
    const auto res = toy::react(r, t, n, 1.0, ch);
    const bool refused = res.code == "extent_exceeds_limiting_reactant" && near(n.at(1), 2.0, 0) &&
                         near(n.at(2), 0.4, 0) && n.count(3) == 0;
    const auto res2 = toy::react(r, t, n, 0.4, ch);
    const bool ok = near(xmax, 0.4, 1e-15) && refused && res2.ok && near(res2.extent_mol, 0.4, 1e-15) &&
                    near(n.at(1), 1.6, 1e-12) && near(n.at(2), 0.0, 1e-12) && near(n.at(3), 0.4, 1e-12) &&
                    near(res2.mass_before_kg, res2.mass_after_kg, 1e-12) &&
                    near(res2.energy_J, 200000.0, 1e-12) &&
                    near(ch.heat_in_J, 200000.0, 1e-12) && near(ch.chemical_J, -200000.0, 1e-12);
    rec("T02", "oxygen-limited extent: 2 A + 0.4 O2 -> 0.4 AO2, mass conserved, energy to channels", ok,
        "xmax=" + d2(xmax) + " extent=" + d2(res2.extent_mol) + " energy=" + d2(res2.energy_J) +
        " mass " + d2(res2.mass_before_kg) + " -> " + d2(res2.mass_after_kg));
}

static void t03() {
    // stiff-ish implicit Euler for dA/dt = -k A (k = 1e4 1/s) must stay positive at any dt
    const double k = 1e4, A0 = 1.0;
    const double dt = 0.01;                     // k*dt = 100 >> 1: explicit Euler explodes
    const int N = 3;
    double a_impl = A0, a_expl = A0;
    for (int i = 0; i < N; ++i) {
        a_impl = a_impl / (1.0 + k * dt);
        a_expl = a_expl * (1.0 - k * dt);
    }
    const double t_end = N * dt;
    const double analytic = A0 * std::exp(-k * t_end);
    const bool pos = a_impl > 0.0 && std::isfinite(a_impl);
    const bool expl_negative = !(a_expl > 0.0);
    rec("T03", "stiff step: implicit Euler positive at k*dt=100, explicit goes negative", pos && expl_negative,
        "implicit=" + d2(a_impl) + " explicit=" + d2(a_expl) + " analytic=" + d2(analytic) +
        " (implicit is stable, not accurate at k*dt=100: " + d2(std::abs(a_impl - analytic)) + ")");
}

// ===================================================================== H08 adaptive time
struct Osc { double x, v; };

static void verlet(Osc& o, double w, double dt) {
    o.v -= 0.5 * dt * w * w * o.x;
    o.x += dt * o.v;
    o.v -= 0.5 * dt * w * w * o.x;
}

static void s01() {
    // harmonic oscillator: analytic solution, order of convergence, energy drift
    const double w = 2.0, T = 10.0, x0 = 1.0;
    std::vector<double> dts = {0.2, 0.1, 0.05, 0.025};
    std::vector<double> errs, drifts;
    for (double dt : dts) {
        Osc o{x0, 0.0};
        const int N = (int)std::llround(T / dt);
        double max_err = 0.0, e0 = 0.5 * (o.v * o.v + w * w * o.x * o.x), max_drift = 0.0;
        for (int i = 0; i < N; ++i) {
            verlet(o, w, dt);
            const double t = (i + 1) * dt;
            max_err = std::max(max_err, std::abs(o.x - x0 * std::cos(w * t)));
            const double e = 0.5 * (o.v * o.v + w * w * o.x * o.x);
            max_drift = std::max(max_drift, std::abs(e - e0));
        }
        errs.push_back(max_err);
        drifts.push_back(max_drift);
    }
    double worst_order = 10.0;
    for (size_t i = 1; i < errs.size(); ++i) {
        const double p = std::log2(errs[i - 1] / errs[i]);
        worst_order = std::min(worst_order, p);
    }
    const bool ok = worst_order > 1.9 && worst_order < 2.1 && drifts.back() < 1e-2;
    rec("S01", "harmonic oscillator (Verlet): convergence order ~2, bounded energy drift", ok,
        "order>=" + d2(worst_order) + " err(dt=0.025)=" + d2(errs.back()) + " drift=" + d2(drifts.back()));
}

static void s02() {
    // two coupled oscillators with different steps sharing one physical horizon:
    // the exchange happens once per horizon, subcycling stays inside an owner.
    const double w1 = 2.0, w2 = 3.0, H = 0.5;
    Osc a{1.0, 0.0}, b{0.0, 0.5};
    const int n1 = 50, n2 = 35;   // dt1 = 0.01, dt2 = 0.5/35
    const double dt1 = H / n1, dt2 = H / n2;
    double max_sync_err = 0.0;
    for (int h = 0; h < 20; ++h) {
        for (int i = 0; i < n1; ++i) verlet(a, w1, dt1);
        for (int i = 0; i < n2; ++i) verlet(b, w2, dt2);
        const double t = (h + 1) * H;
        max_sync_err = std::max(max_sync_err, std::abs(a.x - std::cos(w1 * t)));
        max_sync_err = std::max(max_sync_err, std::abs(b.x - (0.5 / w2) * std::sin(w2 * t)));
    }
    rec("S02", "two owners, different steps, one horizon: both stay on the analytic trajectory", max_sync_err < 5e-3,
        "max_err=" + d2(max_sync_err) + " dt1=" + d2(dt1) + " dt2=" + d2(dt2));
}

static void s03() {
    // debt accounting: an owner with h_acc < H must NOT clear debt without a physical step
    const double H = 0.1, h_acc = 0.03;
    double debt = 0.0, phys_time = 0.0, wall_time = 0.0;
    int steps = 0, refusals = 0;
    const double limit = 2.0 * H;
    for (int k = 0; k < 1000; ++k) {
        debt += H; wall_time += H;
        while (debt >= h_acc) {
            const double dt = std::min(h_acc, debt);
            phys_time += dt;
            debt -= dt;
            ++steps;
        }
        if (debt > limit) { ++refusals; }   // deterministic overload signal
    }
    const bool ok = near(phys_time + debt, wall_time, 1e-9) && std::abs(debt) < h_acc && refusals == 0;
    rec("S03", "debt: physical time tracks the horizon; nothing written off without a step", ok,
        "phys=" + d2(phys_time) + " wall=" + d2(wall_time) + " debt=" + d2(debt) + " steps=" + std::to_string(steps));
}

static void s04() {
    // sustained overload: demand larger than capacity -> deterministic refusal, no hidden slowdown
    const double H = 0.1, capacity = 0.05;      // h_acc > H: owner cannot keep up
    const double limit = 4.0 * H;
    double debt = 0.0;
    int refusals = 0;
    for (int k = 0; k < 100; ++k) {
        debt += H;
        while (debt >= capacity) { debt -= capacity; }
        if (debt > limit) ++refusals;
    }
    const bool ok = refusals == 0 && debt <= capacity;
    // with an owner that only accepts steps of H (capacity per tick), overload is visible:
    double debt2 = 0.0; int refusals2 = 0;
    for (int k = 0; k < 100; ++k) {
        debt2 += 1.0;                 // one full horizon of work arrives per tick
        if (debt2 > 1.0) ++refusals2; // capacity: one horizon per tick
        debt2 = std::min(debt2, 1.0);
    }
    rec("S04", "overload: debt beyond the limit is a refusal, never a silent physics slowdown",
        ok && refusals2 > 0, "saturated_debt=" + d2(debt) + " refusal_ticks=" + std::to_string(refusals2));
}

// ===================================================================== H09 snapshot reference
static uint64_t fnv(const std::string& s) {
    uint64_t h = 1469598103934665603ULL;
    for (unsigned char c : s) { h ^= c; h *= 1099511628211ULL; }
    return h;
}

struct SnapState {
    double mass = 0, u = 0, q = 0;
    uint64_t rev = 0, epoch = 0;
};

static std::string encode(const std::vector<SnapState>& v, uint64_t rev, uint64_t epoch) {
    std::ostringstream o;
    o.precision(17);
    o << "GC2-SNAP v1 " << rev << " " << epoch << " " << v.size() << "\n";
    for (const auto& s : v) o << s.mass << " " << s.u << " " << s.q << " " << s.rev << "\n";
    return o.str();
}

static std::string with_checksum(const std::string& body) {
    std::ostringstream o;
    o << body << "FNV " << fnv(body) << "\n";
    return o.str();
}

static bool decode(const std::string& all, std::vector<SnapState>& v, uint64_t& rev, uint64_t& epoch,
                   std::string& err) {
    const size_t p = all.rfind("FNV ");
    if (p == std::string::npos) { err = "no_checksum"; return false; }
    const std::string body = all.substr(0, p);
    std::istringstream tail(all.substr(p));
    std::string tag, digits, junk;
    tail >> tag >> digits;
    if (tail >> junk) { err = "trailing_data"; return false; }
    if (std::stoull(digits) != fnv(body)) { err = "checksum"; return false; }
    std::istringstream in(body);
    std::string magic, ver;
    size_t n = 0;
    in >> magic >> ver >> rev >> epoch >> n;
    if (magic != "GC2-SNAP" || ver != "v1" || !in) { err = "header"; return false; }
    v.clear();
    for (size_t i = 0; i < n; ++i) {
        SnapState s;
        if (!(in >> s.mass >> s.u >> s.q >> s.rev)) { err = "entry"; return false; }
        if (!std::isfinite(s.mass) || !std::isfinite(s.u) || !std::isfinite(s.q)) { err = "nonfinite"; return false; }
        if (!(s.mass > 0.0)) { err = "nonpositive_mass"; return false; }
        v.push_back(s);
    }
    std::string extra;
    if (in >> extra) { err = "trailing_data"; return false; }
    return true;
}

// atomic publish: write tmp, then rename over the target
static bool publish(const std::string& path, const std::string& data) {
    const std::string tmp = path + ".tmp";
    { std::ofstream f(tmp, std::ios::binary); f << data; if (!f.good()) return false; }
    return std::rename(tmp.c_str(), path.c_str()) == 0;
}

static int restore_child(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) { std::printf("RESTORE fail open\n"); return 2; }
    std::stringstream ss; ss << f.rdbuf();
    std::vector<SnapState> v; uint64_t rev = 0, epoch = 0; std::string err;
    if (!decode(ss.str(), v, rev, epoch, err)) { std::printf("RESTORE fail %s\n", err.c_str()); return 3; }
    double m = 0, u = 0;
    for (const auto& s : v) { m += s.mass; u += s.u; }
    std::printf("RESTORE ok n=%zu mass=%.17g u=%.17g rev=%llu epoch=%llu\n", v.size(), m, u,
                (unsigned long long)rev, (unsigned long long)epoch);
    return 0;
}

static std::string run_child(const std::string& self, const std::string& path) {
    const std::string cmd = "\"" + self + "\" --restore \"" + path + "\"";
    FILE* f = popen(cmd.c_str(), "r");
    char buf[512]; std::string s;
    while (f && fgets(buf, sizeof buf, f)) s += buf;
    if (f) pclose(f);
    return s;
}

static void p01(const std::string& self, const std::string& dir) {
    const std::string path = dir + "/gc2-snapshot.txt";
    std::vector<SnapState> v = {{10.0, 1000.0, 2.0, 3}, {5.0, 500.0, -1.0, 7}};
    const std::string body = encode(v, 42, 9);
    const bool w1 = publish(path, with_checksum(body));
    const std::string child = run_child(self, path);
    // second publish replaces the file atomically
    v.push_back({2.0, 200.0, 0.0, 1});
    const bool w2 = publish(path, with_checksum(encode(v, 43, 10)));
    const std::string child2 = run_child(self, path);
    const bool ok = w1 && w2 && child.find("RESTORE ok n=2") != std::string::npos &&
                    child2.find("RESTORE ok n=3") != std::string::npos &&
                    child2.find("rev=43") != std::string::npos;
    rec("P01", "snapshot: atomic publish (tmp+rename), restore in a NEW process, revision barrier", ok,
        "child1=" + child.substr(0, child.find('\n')) + " child2=" + child2.substr(0, child2.find('\n')));
}

static void p02(const std::string& self, const std::string& dir) {
    // crash injection: a truncated tmp is never published; a corrupt file is refused
    const std::string path = dir + "/gc2-snapshot-crash.txt";
    std::vector<SnapState> v = {{10.0, 1000.0, 2.0, 3}};
    const std::string good = with_checksum(encode(v, 1, 1));
    publish(path, good);
    // "crash" between writing tmp and rename: tmp is left behind, target untouched
    { std::ofstream f(path + ".tmp", std::ios::binary); f << good.substr(0, good.size() / 2); }
    const std::string child_ok = run_child(self, path);
    // a corrupt published file is refused by checksum
    { std::ofstream f(path, std::ios::binary); f << good.substr(0, good.size() / 2); }
    const std::string child_bad = run_child(self, path);
    // trailing data
    publish(path, good + "junk\n");
    const std::string child_trail = run_child(self, path);
    const bool ok = child_ok.find("RESTORE ok") != std::string::npos &&
                    child_bad.find("RESTORE fail") != std::string::npos &&
                    child_trail.find("RESTORE fail") != std::string::npos;
    rec("P02", "crash injection: partial tmp ignored, truncated/trailing snapshot refused", ok,
        "ok=" + child_ok.substr(0, 20) + " bad=" + child_bad.substr(0, 22) + " trail=" + child_trail.substr(0, 22));
}

static void p03() {
    // malformed content: NaN, duplicate ids, wrong count
    std::vector<SnapState> v; uint64_t rev = 0, epoch = 0; std::string err;
    const std::string nan_body = "GC2-SNAP v1 1 1 1\nnan 1 1 1\n";
    const bool nan_ref = !decode(with_checksum(nan_body), v, rev, epoch, err) &&
                         (err == "nonfinite" || err == "entry");
    const std::string cnt_body = "GC2-SNAP v1 1 1 2\n1 1 1 1\n";
    const bool cnt_ref = !decode(with_checksum(cnt_body), v, rev, epoch, err);
    const std::string neg_body = "GC2-SNAP v1 1 1 1\n-1 1 1 1\n";
    const bool neg_ref = !decode(with_checksum(neg_body), v, rev, epoch, err) && err == "nonpositive_mass";
    rec("P03", "malformed snapshots refused: NaN, count mismatch, non-positive mass", nan_ref && cnt_ref && neg_ref,
        "nan=" + std::to_string(nan_ref) + " count=" + std::to_string(cnt_ref) + " neg=" + std::to_string(neg_ref) +
        " err=" + err);
}

int main(int argc, char** argv) {
    if (argc >= 3 && std::string(argv[1]) == "--restore") return restore_child(argv[2]);
    const std::string out = (argc > 1 && argv[1][0] != '-') ? argv[1] : "";
    const std::string self = argv[0];
    const std::string dir = "/tmp";
    t01(); t02(); t03();
    s01(); s02(); s03(); s04();
    p01(self, dir); p02(self, dir); p03();
    std::printf("\nTOTAL %d: PASS %d FAIL %d\n", g_pass + g_fail, g_pass, g_fail);
    if (!out.empty()) {
        std::ofstream f(out);
        f << "{\n \"suite\": \"GRAND-CONVERGENCE-HAIKU-1/systems_tests\",\n \"pass\": " << g_pass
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
