// GRAND-CONVERGENCE-HAIKU-1 · TESTS/k4_time_transaction_tests.cpp · stage 04_TIME
//
// T26/T27: K4 (oscillator, h_acc, debt/overload) integrated with the stage-01
// transactional layer (gc2::World).  Every horizon-boundary exchange goes
// through tc::TimeGateway at a SAFE exchange point; the only side effect is a
// gc2::World::exchange(work_ext) transaction.  Checked: ledger residual,
// idempotent replay, conflict refusal, sink refusal leaves time state
// untouched, h_acc accuracy bound and the red case at 4 ticks.
//
// Build:
//   g++ -std=c++20 -O2 -ffp-contract=off -fno-fast-math \
//       -I <base>/project/Source/Game/AM/Convergence -I SOURCE \
//       TESTS/k4_time_transaction_tests.cpp -o k4_time_transaction_tests
// Run: ./k4_time_transaction_tests out.json [oracle_inputs.json]
#include "gc2.hpp"
#include "time_causality.hpp"

#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

using namespace tc;

static int g_pass = 0, g_fail = 0;
struct Row { std::string id, name, verdict, detail; };
static std::vector<Row> g_rows;

static void rec(const char* id, const char* name, bool ok, const std::string& detail) {
    (ok ? g_pass : g_fail)++;
    g_rows.push_back({id, name, ok ? "PASS" : "FAIL", detail});
    std::printf("[%s] %s %s — %s\n", ok ? "PASS" : "FAIL", id, name, detail.c_str());
}
static std::string esc(const std::string& s) {
    std::string r;
    for (char c : s) {
        if (c == '"' || c == '\\') { r += '\\'; r += c; }
        else if (c == '\n') r += "\\n";
        else r += c;
    }
    return r;
}
static std::string jn(double v) { return std::isfinite(v) ? dv(v) : "null"; }
static std::string jb(bool b) { return b ? "true" : "false"; }

static uct::State mk_state(double m, double U) {
    uct::State s;
    s.mass_kg = m;
    s.internal_energy_J = U;
    s.temperature_K = 300.0;
    s.volume_m3 = 0.01;
    return s;
}

struct K4Out {
    double max_ledger_residual = 0.0;
    double work_ext_channel = 0.0;
    double cum_d0 = 0.0, cum_d1 = 0.0;
    double err0 = 0.0, err1 = 0.0;
    int applied = 0, skipped_zero = 0, frames = 0, ticks_per_horizon = 0;
    double p95_debt_8x4 = 0.0;
    double h_acc_verlet = 0.0;
    double err_at_hacc = 0.0, err_at_4ticks = 0.0;
    bool replay_ok = false, conflict_ok = false, sink_refused_ok = false, unsafe_ok = false;
    bool ledger_ok = false, channel_ok = false;
};

static K4Out g_k4;

static void t26() {
    const double dt = 1.0 / 60.0;
    const double w = 2.0 * kPi;
    const i64 hmax0 = 1, hmax1 = 2, H = 6;
    const int frames = 10;
    Osc o0{1.0, 0.0}, o1{0.5, 0.0};
    const double E0_0 = osc_energy(o0, w), E0_1 = osc_energy(o1, w);

    gc2::World world;
    const uint64_t ea = world.create(mk_state(1.0, E0_0));
    const uint64_t eb = world.create(mk_state(1.0, E0_1));
    world.mark_ledger_baseline();

    TimeGateway gw;
    std::vector<Owner> bk(2);
    double prev0 = E0_0, prev1 = E0_1, cum0 = 0.0, cum1 = 0.0;
    double max_res = 0.0, last_d0 = 0.0, last_d1 = 0.0;
    int applied = 0, skipped = 0;
    bool all_exchange_ok = true;
    i64 last_tick = 0;
    for (int f = 1; f <= frames; ++f) {
        for (i64 k = 0; k < H / hmax0; ++k) osc_verlet_step(o0, w, hmax0 * dt);
        for (i64 k = 0; k < H / hmax1; ++k) osc_verlet_step(o1, w, hmax1 * dt);
        const i64 tick = (i64)f * H;
        bk[0].committed = bk[0].visible = tick;
        bk[1].committed = bk[1].visible = tick;
        const double e0 = osc_energy(o0, w), e1 = osc_energy(o1, w);
        const double d0 = e0 - prev0, d1 = e1 - prev1;
        if (d0 != 0.0) {
            std::string why;
            const bool ok = gw.exchange(bk, 0, 1, tick, d0, (uint64_t)f, [&](double amt) {
                gc2::Exchange ex;
                ex.entity = ea; ex.seq = (uint64_t)f; ex.energy_J = amt;
                ex.channel = gc2::ExchangeChannel::work_ext;
                return world.exchange(ex) == gc2::Code::ok;
            }, &why);
            if (!ok) all_exchange_ok = false; else { ++applied; cum0 += d0; last_d0 = d0; }
        } else { ++skipped; }
        if (d1 != 0.0) {
            std::string why;
            const uint64_t seq1 = 100000ULL + (uint64_t)f;
            const bool ok = gw.exchange(bk, 0, 1, tick, d1, seq1, [&](double amt) {
                gc2::Exchange ex;
                ex.entity = eb; ex.seq = seq1; ex.energy_J = amt;
                ex.channel = gc2::ExchangeChannel::work_ext;
                return world.exchange(ex) == gc2::Code::ok;
            }, &why);
            if (!ok) all_exchange_ok = false; else { ++applied; cum1 += d1; last_d1 = d1; }
        } else { ++skipped; }
        max_res = std::max(max_res, std::abs(world.ledger_residual()));
        prev0 = e0; prev1 = e1;
        last_tick = tick;
    }
    const double Ua = world.entity(ea)->state.internal_energy_J;
    const double Ub = world.entity(eb)->state.internal_energy_J;
    const bool ledger_ok = max_res < 1e-9 && std::abs(world.ledger_residual()) < 1e-9;
    const bool channel_ok = std::abs(world.channels().work_ext_J - (cum0 + cum1)) < 1e-9 &&
                            std::abs(Ua - (E0_0 + cum0)) < 1e-9 && std::abs(Ub - (E0_1 + cum1)) < 1e-9;
    // accuracy vs analytic at T = frames*H*dt = 1.0 s
    const double T = frames * H * dt;
    const double err0 = std::abs(o0.x - (1.0 * std::cos(w * T)));
    const double err1 = std::abs(o1.x - (0.5 * std::cos(w * T)));
    const double tol = 1e-2;
    // replay of the last owner-0 exchange: same (tick, seq, amount) -> replay, no double apply
    std::string why;
    const double Ua_before = world.entity(ea)->state.internal_energy_J;
    const bool replay = gw.exchange(bk, 0, 1, last_tick, last_d0, (uint64_t)frames, [&](double) {
        return false;   // must not be called on replay
    }, &why) && why == "replay" && world.entity(ea)->state.internal_energy_J == Ua_before;
    const bool conflict = !gw.exchange(bk, 0, 1, last_tick, last_d0 + 1.0, (uint64_t)frames, [&](double) {
        return false;
    }, &why) && why == "conflict" && world.entity(ea)->state.internal_energy_J == Ua_before;
    // sink refusal: fresh key, unknown entity -> gc2 refuses; time state and world unchanged
    const double ca_before = world.channels().work_ext_J;
    bk[0].value = 0.0; bk[1].value = 0.0;
    const bool sink_ref = !gw.exchange(bk, 0, 1, last_tick, 1.0, 777777ULL, [&](double amt) {
        gc2::Exchange ex;
        ex.entity = 0; ex.seq = 777777ULL; ex.energy_J = amt;
        ex.channel = gc2::ExchangeChannel::work_ext;
        return world.exchange(ex) == gc2::Code::ok;
    }, &why) && why == "sink_refused" && bk[0].value == 0.0 && bk[1].value == 0.0 &&
        world.channels().work_ext_J == ca_before;
    // unsafe point: gateway refuses before calling the sink
    bool sink_called = false;
    const bool unsafe = !gw.exchange(bk, 0, 1, last_tick - 1, 1.0, 888888ULL, [&](double) {
        sink_called = true; return true;
    }, &why) && why == "not_safe_point" && !sink_called;

    g_k4.max_ledger_residual = max_res;
    g_k4.work_ext_channel = world.channels().work_ext_J;
    g_k4.cum_d0 = cum0; g_k4.cum_d1 = cum1;
    g_k4.err0 = err0; g_k4.err1 = err1;
    g_k4.applied = applied; g_k4.skipped_zero = skipped; g_k4.frames = frames;
    g_k4.ticks_per_horizon = (int)H;
    g_k4.replay_ok = replay; g_k4.conflict_ok = conflict; g_k4.sink_refused_ok = sink_ref;
    g_k4.unsafe_ok = unsafe; g_k4.ledger_ok = ledger_ok; g_k4.channel_ok = channel_ok;

    const bool ok = all_exchange_ok && applied > 0 && applied + skipped == 2 * frames && ledger_ok && channel_ok &&
                    err0 <= tol && err1 <= tol && replay && conflict && sink_ref && unsafe;
    rec("T26", "K4 oscillator + gc2 transaction layer: safe-point work_ext exchange, ledger closed, replay/conflict/sink/unsafe",
        ok, "applied=" + std::to_string(applied) + " skipped=" + std::to_string(skipped) +
        " residual=" + jn(max_res) + " work_ext=" + jn(world.channels().work_ext_J) +
        " err0=" + jn(err0) + " err1=" + jn(err1) + " replay=" + jb(replay) + " conflict=" + jb(conflict) +
        " sink_ref=" + jb(sink_ref) + " unsafe=" + jb(unsafe));
}

static void t27() {
    // K4 accuracy bound of Verlet: w*h <= sqrt(24 tol / (w T)); h=1 tick is inside, 4 ticks is outside (red).
    const double dt = 1.0 / 60.0, w = 2.0 * kPi, tol = 1e-2;
    const int na = 45;                       // 45 ticks of 1 tick = 0.75 s
    const double T = na * 1 * dt;
    const double h_acc = std::sqrt(24.0 * tol / (w * T)) / w;   // seconds
    Osc a{1.0, 0.0};
    for (int i = 0; i < na; ++i) osc_verlet_step(a, w, 1 * dt);
    const double err1 = std::abs(a.x - std::cos(w * T));
    Osc b{1.0, 0.0};
    const int nb = 11;                       // 11 steps of 4 ticks = 0.7333 s (phase where |sin| ~ 1)
    for (int i = 0; i < nb; ++i) osc_verlet_step(b, w, 4 * dt);
    const double err4 = std::abs(b.x - std::cos(w * (nb * 4 * dt)));
    // debt/overload K4 scenario: 8 owners / 4 slots, 1000 frames, cap 100
    TimeGraph g;
    for (int i = 0; i < 8; ++i) g.add_owner("k" + std::to_string(i), 0, 1, 1);
    g.slots = 4; g.frame_ticks = 1; g.debt_cap = 100;
    for (int f = 0; f < 1000; ++f) g.run_frame(1);
    std::vector<i64> maxpf(1000, 0);
    for (int f = 0; f < 1000; ++f)
        for (int i = 0; i < 8; ++i) maxpf[f] = std::max(maxpf[f], g.debt_samples[i][f]);
    const double p95 = percentile_nearest_rank(maxpf, 0.95);
    g_k4.p95_debt_8x4 = p95;
    g_k4.h_acc_verlet = h_acc;
    g_k4.err_at_hacc = err1; g_k4.err_at_4ticks = err4;
    const bool acc_ok = 1 * dt <= h_acc && 4 * dt > h_acc && err1 <= tol && err4 > tol;
    const bool debt_ok = p95 > 200.0 && g.overload_frames > 0 && g.owners[0].debt_ticks() == 500 &&
                         g.owners[0].committed + g.owners[0].debt_ticks() == 1000;
    const bool ok = acc_ok && debt_ok;
    rec("T27", "K4 h_acc bound: Verlet 1 tick passes, 4 ticks exceeds tolerance; 1000-frame debt p95 recorded",
        ok, "h_acc=" + jn(h_acc) + " err@1tick=" + jn(err1) + " err@4ticks=" + jn(err4) +
        " p95_debt=" + jn(p95) + " debt0=" + std::to_string(g.owners[0].debt_ticks()) +
        " overload_frames=" + std::to_string(g.overload_frames));
}

int main(int argc, char** argv) {
    const std::string out_path = (argc > 1) ? argv[1] : "k4-integration.json";
    const std::string oracle_path = (argc > 2) ? argv[2] : "";

    t26(); t27();

    {
        std::ofstream o(out_path);
        o << "{\n \"stage\": \"04_TIME\",\n \"suite\": \"k4_transaction\",\n \"tests\": [\n";
        for (size_t i = 0; i < g_rows.size(); ++i) {
            o << "  {\"id\": \"" << esc(g_rows[i].id) << "\", \"name\": \"" << esc(g_rows[i].name) << "\", \"verdict\": \""
              << g_rows[i].verdict << "\", \"detail\": \"" << esc(g_rows[i].detail) << "\"}"
              << (i + 1 < g_rows.size() ? "," : "") << "\n";
        }
        o << " ],\n \"pass\": " << g_pass << ",\n \"fail\": " << g_fail << ",\n";
        o << " \"k4\": {\"max_ledger_residual\": " << jn(g_k4.max_ledger_residual) << ", \"work_ext_channel\": "
          << jn(g_k4.work_ext_channel) << ", \"cum_d0\": " << jn(g_k4.cum_d0) << ", \"cum_d1\": " << jn(g_k4.cum_d1)
          << ", \"err0\": " << jn(g_k4.err0) << ", \"err1\": " << jn(g_k4.err1) << ", \"applied\": " << g_k4.applied
          << ", \"skipped_zero\": " << g_k4.skipped_zero << ", \"frames\": " << g_k4.frames
          << ", \"ticks_per_horizon\": " << g_k4.ticks_per_horizon << ", \"p95_debt_8x4\": " << jn(g_k4.p95_debt_8x4)
          << ", \"h_acc_verlet_s\": " << jn(g_k4.h_acc_verlet) << ", \"err_at_hacc\": " << jn(g_k4.err_at_hacc)
          << ", \"err_at_4ticks\": " << jn(g_k4.err_at_4ticks) << ", \"replay_ok\": " << jb(g_k4.replay_ok)
          << ", \"conflict_ok\": " << jb(g_k4.conflict_ok) << ", \"sink_refused_ok\": " << jb(g_k4.sink_refused_ok)
          << ", \"unsafe_ok\": " << jb(g_k4.unsafe_ok) << ", \"ledger_ok\": " << jb(g_k4.ledger_ok)
          << ", \"channel_ok\": " << jb(g_k4.channel_ok) << "}\n}\n";
    }
    if (!oracle_path.empty()) {
        std::ofstream o(oracle_path);
        o << "{\n \"stage\": \"04_TIME\",\n \"k4\": {\"max_ledger_residual\": " << jn(g_k4.max_ledger_residual)
          << ", \"work_ext_channel\": " << jn(g_k4.work_ext_channel) << ", \"cum_d0\": " << jn(g_k4.cum_d0)
          << ", \"cum_d1\": " << jn(g_k4.cum_d1) << ", \"applied\": " << g_k4.applied
          << ", \"skipped_zero\": " << g_k4.skipped_zero << ", \"frames\": " << g_k4.frames
          << ", \"err0\": " << jn(g_k4.err0) << ", \"err1\": " << jn(g_k4.err1)
          << ", \"p95_debt_8x4\": " << jn(g_k4.p95_debt_8x4) << ", \"h_acc_verlet_s\": " << jn(g_k4.h_acc_verlet)
          << ", \"err_at_hacc\": " << jn(g_k4.err_at_hacc) << ", \"err_at_4ticks\": " << jn(g_k4.err_at_4ticks)
          << ", \"replay_ok\": " << jb(g_k4.replay_ok) << ", \"conflict_ok\": " << jb(g_k4.conflict_ok)
          << ", \"sink_refused_ok\": " << jb(g_k4.sink_refused_ok) << ", \"unsafe_ok\": " << jb(g_k4.unsafe_ok)
          << "}\n}\n";
    }
    std::printf("TOTAL %d: PASS %d FAIL %d\n", g_pass + g_fail, g_pass, g_fail);
    return g_fail ? 1 : 0;
}
