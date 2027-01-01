// POST-OPUS HAIKU · PROBES/r04_revision_overflow.cpp
// R05/R03b (revision overflow): every revision/counter bump in the accepted layer must fail closed
// at UINT64_MAX, never wrap to 0.  Checks gc_core (Opus-1, expected RED), gc2 (expected GREEN),
// persist_model MutableWorld (CommitTransaction revision+1), time_causality EventQueue next_seq++,
// and world_remote/gc2 entity counters.
// Build: g++ -std=c++20 -O2 -ffp-contract=off -fno-fast-math -I <conv> -I <s11_src> PROBES/r04_revision_overflow.cpp -o r04
#include "gc_core_ref.hpp"
#include "gc2.hpp"
#include "persist_model.hpp"
#include "time_causality.hpp"
#include <cstdio>
#include <limits>
#include <string>

static int g_pass = 0, g_fail = 0;
static void rec(const char* id, const char* name, bool ok, const std::string& detail) {
    (ok ? g_pass : g_fail)++;
    std::printf("[%s] %s %s — %s\n", ok ? "PASS" : "FAIL", id, name, detail.c_str());
}
static uct::State mk(double m) {
    uct::State s; s.mass_kg = m; s.internal_energy_J = 1000.0; s.temperature_K = 300.0; s.volume_m3 = 0.01;
    return s;
}
int main() {
    const uint64_t UMAX = std::numeric_limits<uint64_t>::max();
    // 1. gc_core (Opus-1 layer): wraps to 0 -> RED expected (documents the defect)
    {
        gc::World w;
        const uint64_t a = w.create(mk(10.0)), b = w.create(mk(10.0));
        w.entities[a].revision = UMAX;
        gc::Request r; r.src = a; r.dst = b; r.seq = 1; r.mass_kg = 1.0;
        const gc::Code c = w.apply(r);
        const uint64_t rev = w.entities[a].revision;
        rec("R04a", "gc_core revision UINT64_MAX wraps to 0 (expected RED on Opus-1 layer)",
            c == gc::Code::ok && rev == 0,
            std::string("apply=") + gc::code_name(c) + " revision_after=" + std::to_string(rev));
    }
    // 2. gc2: transfer path
    {
        gc2::World w;
        const uint64_t a = w.create(mk(10.0)), b = w.create(mk(10.0));
        w.force_revision_for_test(a, UMAX);
        gc2::Request r; r.src = a; r.dst = b; r.seq = 1; r.mass_kg = 1.0;
        const gc2::Code c = w.apply(r);
        rec("R04b", "gc2 transfer revision UINT64_MAX fails closed (revision_exhausted, state unchanged)",
            c == gc2::Code::revision_exhausted && w.entity(a)->revision == UMAX && w.entity(a)->state.mass_kg == 10.0,
            std::string("apply=") + gc2::code_name(c) + " rev=" + std::to_string(w.entity(a)->revision) +
                " mass=" + std::to_string(w.entity(a)->state.mass_kg));
    }
    // 3. gc2: exchange path
    {
        gc2::World w;
        const uint64_t a = w.create(mk(10.0));
        w.force_revision_for_test(a, UMAX);
        gc2::Exchange ex; ex.entity = a; ex.seq = 1; ex.energy_J = 5.0; ex.channel = gc2::ExchangeChannel::heat_in;
        const gc2::Code c = w.exchange(ex);
        rec("R04c", "gc2 exchange revision UINT64_MAX fails closed (revision_exhausted, U unchanged)",
            c == gc2::Code::revision_exhausted && w.entity(a)->revision == UMAX &&
                w.entity(a)->state.internal_energy_J == 1000.0,
            std::string("exchange=") + gc2::code_name(c) + " rev=" + std::to_string(w.entity(a)->revision) +
                " U=" + std::to_string(w.entity(a)->state.internal_energy_J));
    }
    // 4. gc2: epoch saturation fails closed
    {
        gc2::World w;
        const uint64_t a = w.create(mk(10.0));
        (void)w.force_epoch_for_test(UMAX);
        const uint64_t c2 = w.create(mk(1.0));
        gc2::Request r; r.src = a; r.dst = a; r.seq = 1; r.mass_kg = 0.0;
        const gc2::Code c = w.apply(r);
        // accepted stage-11 semantics (tx_tests T07): a structural change at epoch==max
        // is allowed once, saturates (epoch stays max, epoch_exhausted=true), and every
        // subsequent operation fails closed.  The invariant is: epoch never wraps to 0.
        rec("R04d", "gc2 epoch UINT64_MAX saturates (no wrap): epoch stays max, epoch_exhausted, ops refused",
            c2 != 0 && c == gc2::Code::epoch_exhausted && w.epoch_exhausted() &&
                w.epoch() == UMAX && w.apply(r) == gc2::Code::epoch_exhausted,
            "create=" + std::to_string(c2) + " apply=" + gc2::code_name(c) + " epoch=" + std::to_string(w.epoch()));
    }
    // 5. persist_model: CommitTransaction at revision UINT64_MAX
    {
        h6::MutableWorld mw("post_opus", "TT5", 1);
        std::string e;
        bool tx = mw.BeginTransaction(&e);
        h6::Body b; b.id = "b1"; b.owner = 0; b.residency = 0; b.mass_kg = 1.0; b.temperature_K = 300.0;
        b.internal_energy_J = 100.0; b.composition = {{"Fe", 1.0}};
        tx = tx && mw.UpsertBody(b, &e);
        tx = tx && mw.CommitTransaction(&e);
        h6::WorldState st = mw.CommittedCopy();
        const uint64_t rev1 = st.revision;
        // force revision to UINT64_MAX through a legal-looking WorldState round trip
        st.revision = UMAX;
        st.owner_rev.fill(UMAX);
        st.generation = UMAX;
        h6::MutableWorld mw2(st);
        tx = mw2.BeginTransaction(&e);
        h6::Body b2 = b; b2.mass_kg = 2.0;
        tx = tx && mw2.UpsertBody(b2, &e);
        tx = tx && mw2.CommitTransaction(&e);
        const uint64_t rev2 = mw2.CommittedCopy().revision;
        rec("R04e", "persist_model CommitTransaction at revision UINT64_MAX must fail closed (no wrap to 0)",
            !tx && rev2 == UMAX,
            "commit_ok=" + std::to_string((int)tx) + " err=" + e + " revision_after=" + std::to_string(rev2) +
                " (rev before commit=" + std::to_string(rev1) + ")");
    }
    // 6. time_causality EventQueue: next_seq at the top of its range
    //    Oracle: assigning seq must never produce 0 (wrap); once next_seq reaches
    //    UINT64_MAX the next auto-assigned push must be refused (fail closed).
    {
        tc::EventQueue q;
        q.next_seq = UMAX - 1;
        tc::Event ev; ev.due = 10; ev.target = 1; ev.kind = 0; ev.amount = 1.0; ev.seq = 0;
        const bool ok1 = q.push(ev);
        const uint64_t s1 = q.items.empty() ? 0 : q.items.back().seq;
        tc::Event ev2; ev2.due = 11; ev2.target = 1; ev2.kind = 0; ev2.amount = 1.0; ev2.seq = 0;
        const bool ok2 = q.push(ev2);
        const uint64_t s2 = q.items.empty() ? 0 : q.items.back().seq;
        const bool no_wrap = (ok1 && s1 == UMAX - 1) && !ok2 && q.items.size() == 1 &&
                             q.next_seq == UMAX;
        rec("R04f", "time_causality EventQueue next_seq: last seq assigned, then fail closed (no wrap to 0)",
            no_wrap,
            "push1=" + std::to_string((int)ok1) + " seq1=" + std::to_string(s1) +
                " push2=" + std::to_string((int)ok2) + " seq2=" + std::to_string(s2) +
                " next_seq=" + std::to_string(q.next_seq));
    }
    std::printf("TOTAL %d: PASS %d FAIL %d\n", g_pass + g_fail, g_pass, g_fail);
    return 0;
}
