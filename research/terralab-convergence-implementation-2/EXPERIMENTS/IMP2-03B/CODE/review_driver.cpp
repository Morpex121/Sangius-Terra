// IMP2-03B review reproducer: adversarial checks against C's TerraWakeCascade.h (sha 5e1c167c...).
// Read-only review: no C files modified. Standalone g++ 14.2.0.
#include "TerraWakeCascade.h"
#include <cstdio>
#include <cstdint>
#include <vector>
#include <deque>
#include <random>
#include <algorithm>
#include <string>
using TerraActivity::FCascade;
using TerraActivity::Mechanical;
using TerraActivity::Thermal;
using TerraActivity::Electric;

static int Confirmed = 0, NotRepro = 0;
static void Case(const char* id, bool reproduced, const std::string& detail)
{
    if (reproduced) ++Confirmed; else ++NotRepro;
    std::printf("%s %s | %s\n", reproduced ? "REPRODUCED" : "NOT_REPRODUCED", id, detail.c_str());
}

// Differential oracle: bounded run must mark the same vertices/bits as unbounded run.
static bool DiffRun(int V, int Bound, const std::vector<std::pair<int,int>>& Edges,
    const std::vector<std::pair<int,uint8_t>>& Requests, uint64_t Gen,
    std::vector<uint8_t>& OutBounded, std::vector<uint8_t>& OutUnbounded, int& StepsBound)
{
    FCascade A(4, Gen); A.Resize(V); A.SetResidentBound(Bound);
    FCascade B(4, Gen); B.Resize(V);
    for (auto& e : Edges) { A.Connect(e.first, e.second); B.Connect(e.first, e.second); }
    for (auto& r : Requests) { A.Request(r.first, r.second, Gen); B.Request(r.first, r.second, Gen); }
    int Guard = 0;
    while ((A.Residents() || A.DeferredEdges() || A.Missing()) && Guard++ < 100000) A.Drain(4);
    StepsBound = Guard;
    while (B.Backlog()) B.Drain(64);
    OutBounded.assign(V, 0); OutUnbounded.assign(V, 0);
    for (int i = 0; i < V; ++i) { OutBounded[i] = A.Mask(i); OutUnbounded[i] = B.Mask(i); }
    bool same = true;
    for (int i = 0; i < V; ++i) if (OutBounded[i] != OutUnbounded[i]) same = false;
    return same;
}

int main()
{
    // ---- R1: bServed is never assigned -> DeferredEdges() always 0 (vacuous evidence) ----
    {
        FCascade G(4, 5); G.Resize(32); G.SetResidentBound(2);
        for (int i = 1; i < 20; ++i) G.Connect(0, i);
        G.Request(0, 1, 5);
        G.Drain(1); // serves 0, expands until bound 2, remaining edges deferred behind cursor
        const uint64_t Deferred = G.DeferredEdges();
        const uint64_t Outstanding = G.TotalOutstanding();
        const uint64_t Missing = G.Missing();
        const uint64_t Residents = G.Residents();
        // 0 has 19 out-edges; only 2 slots; after Drain(1) at most 2 admitted -> >=17 edges deferred
        bool bug = (Deferred == 0) && (Outstanding == Residents) && (Missing == Residents);
        char buf[256];
        std::snprintf(buf, sizeof(buf), "deferred=%llu outstanding=%llu residents=%llu missing=%llu (19 out-edges, bound 2)",
            (unsigned long long)Deferred, (unsigned long long)Outstanding,
            (unsigned long long)Residents, (unsigned long long)Missing);
        Case("R1_deferred_edges_always_zero_bserved_never_set", bug, buf);
    }
    // ---- R2: CountLostOrInconsistent false positive on legitimate re-admission ----
    {
        FCascade G(4, 7); G.Resize(4); G.SetResidentBound(4);
        G.Request(0, 1, 7); while (G.Residents()) G.Drain(4);
        const uint64_t BadAfterServe = G.CountLostOrInconsistent();
        G.Request(0, 2, 7); // new bit for an already-seen vertex (normal re-admission)
        const uint64_t BadAfterReadmit = G.CountLostOrInconsistent();
        const uint64_t Missing = G.Missing();
        bool bug = (BadAfterServe == 0) && (BadAfterReadmit > 0) && (Missing == 1);
        char buf[256];
        std::snprintf(buf, sizeof(buf), "after_serve=%llu after_readmit=%llu missing=%llu mask0=%u",
            (unsigned long long)BadAfterServe, (unsigned long long)BadAfterReadmit,
            (unsigned long long)Missing, unsigned(G.Mask(0)));
        Case("R2_CountLostOrInconsistent_false_positive_on_readmission", bug, buf);
    }
    // ---- R3: stale ResumeCursor/ResumeBits -> lost bits when a vertex is re-admitted while bResume=1 ----
    {
        // 0 -> 1..4 ; 4 -> 0 with bit 2. Bound 2 defers 0's expansion; 0 re-admitted with bit 2
        // while its first expansion is still unfinished.
        FCascade G(4, 9); G.Resize(8); G.SetResidentBound(2);
        for (int i = 1; i <= 4; ++i) G.Connect(0, i);
        G.Connect(4, 0);
        G.Request(0, 1, 9);
        int Guard = 0;
        while ((G.Residents() || G.DeferredEdges()) && Guard++ < 10000) G.Drain(1);
        const uint8_t M4 = G.Mask(4);
        // Expected: bit 1 (from 0) and bit 2 (from 4's back-edge) should both reach 4? No: 4->0 gives
        // 0 bit 2, then 0 should propagate bit 2 to 1..4. Check Mask(4) has bit 2.
        bool bug = ((M4 & 2) == 0);
        char buf[256];
        std::snprintf(buf, sizeof(buf), "mask4=%u (bit2 expected via 4->0->4), mask0=%u mask1=%u drained=%llu",
            unsigned(M4), unsigned(G.Mask(0)), unsigned(G.Mask(1)),
            (unsigned long long)G.DrainedCount());
        Case("R3_stale_resume_loses_new_bits_on_readmission", bug, buf);
    }
    // ---- R4: OldestPendingAgeTicks returns 0 while ResumeList still has deferred work ----
    {
        FCascade G(4, 11); G.Resize(32); G.SetResidentBound(1);
        for (int i = 1; i < 10; ++i) G.Connect(0, i);
        G.Request(0, 1, 11);
        G.Drain(1); // serves 0, 1 slot -> admits 1, 8 edges deferred in ResumeList
        const uint64_t Ticks = G.OldestPendingAgeTicks();
        const uint64_t Seq = G.OldestPendingAgeSeq();
        const uint64_t Missing = G.Missing();
        bool bug = (Missing <= 1) && (Ticks == 0) && (G.DeferredEdges() == 0);
        char buf[256];
        std::snprintf(buf, sizeof(buf), "ticks_age=%llu seq_age=%llu missing=%llu residents=%zu (deferred work unaged)",
            (unsigned long long)Ticks, (unsigned long long)Seq, (unsigned long long)Missing, G.Residents());
        Case("R4_deferred_work_not_aged_not_in_debt", bug, buf);
    }
    // ---- R5: work per Drain not bounded by BudgetCap (TryResume expands many vertices per call) ----
    {
        FCascade G(4, 13); G.Resize(200); G.SetResidentBound(64); G.SetServiceBudgetCap(1);
        // Many vertices each with fan-out so resume expansion does lots of Enqueue work per Drain.
        for (int i = 1; i < 100; ++i) G.Connect(0, i);
        for (int i = 1; i < 100; ++i) for (int j = 100; j < 160; ++j) G.Connect(i, j);
        G.Request(0, 1, 13);
        uint64_t MaxReqPerDrain = 0, MaxDrained = 0;
        int Guard = 0;
        while ((G.Residents() || G.Missing()) && Guard++ < 100000)
        {
            const auto S0 = G.GetStats().Requests; const auto D0 = G.DrainedCount();
            G.Drain(64);
            const auto S1 = G.GetStats().Requests; const auto D1 = G.DrainedCount();
            MaxReqPerDrain = std::max(MaxReqPerDrain, S1 - S0);
            MaxDrained = std::max(MaxDrained, D1 - D0);
        }
        bool bug = (MaxDrained <= 1) && (MaxReqPerDrain > 8);
        char buf[256];
        std::snprintf(buf, sizeof(buf), "budgetCap=1 max_services=%llu max_enqueue_work_per_drain=%llu",
            (unsigned long long)MaxDrained, (unsigned long long)MaxReqPerDrain);
        Case("R5_work_per_drain_not_bounded_by_budgetcap", bug, buf);
    }
    // ---- R6: mixed-unit OldestPendingAge = max(seq_age, tick_age) ----
    {
        FCascade G(4, 17); G.Resize(4); G.SetResidentBound(4);
        G.Request(0, 1, 17);
        for (int i = 0; i < 50; ++i) G.Drain(0); // ticks grow, no service
        const uint64_t Mixed = G.OldestPendingAge();
        const uint64_t Ticks = G.OldestPendingAgeTicks();
        const uint64_t Seq = G.OldestPendingAgeSeq();
        bool bug = (Mixed == 50) && (Ticks == 50) && (Seq == 0);
        char buf[256];
        std::snprintf(buf, sizeof(buf), "mixed=%llu ticks=%llu seq=%llu (max of two different units)",
            (unsigned long long)Mixed, (unsigned long long)Ticks, (unsigned long long)Seq);
        Case("R6_mixed_unit_age_max", bug, buf);
    }
    // ---- R7: brute-force differential bounded vs unbounded (bits/vertices) ----
    {
        std::mt19937 R(2027);
        int Diffs = 0, Tested = 0; std::string FirstDiff;
        for (int T = 0; T < 400; ++T)
        {
            const int V = 4 + int(R() % 6);
            const int Bound = 1 + int(R() % 3);
            std::vector<std::pair<int,int>> E;
            const int NE = 1 + int(R() % 14);
            for (int i = 0; i < NE; ++i) E.push_back({int(R() % V), int(R() % V)});
            std::vector<std::pair<int,uint8_t>> Q;
            const int NQ = 1 + int(R() % 4);
            for (int i = 0; i < NQ; ++i) Q.push_back({int(R() % V), uint8_t(1u << (R() % 3))});
            std::vector<uint8_t> MB, MU; int Steps = 0;
            const bool Same = DiffRun(V, Bound, E, Q, 99, MB, MU, Steps);
            ++Tested;
            if (!Same)
            {
                ++Diffs;
                if (FirstDiff.empty())
                {
                    char b[512]; int off = std::snprintf(b, sizeof(b), "V=%d bound=%d edges=", V, Bound);
                    for (auto& e : E) off += std::snprintf(b + off, sizeof(b) - off, "%d>%d,", e.first, e.second);
                    off += std::snprintf(b + off, sizeof(b) - off, " req=");
                    for (auto& q : Q) off += std::snprintf(b + off, sizeof(b) - off, "%d:%u,", q.first, unsigned(q.second));
                    off += std::snprintf(b + off, sizeof(b) - off, " bounded=");
                    for (int i = 0; i < V; ++i) off += std::snprintf(b + off, sizeof(b) - off, "%u", unsigned(MB[i]));
                    off += std::snprintf(b + off, sizeof(b) - off, " unbounded=");
                    for (int i = 0; i < V; ++i) off += std::snprintf(b + off, sizeof(b) - off, "%u", unsigned(MU[i]));
                    FirstDiff = b;
                }
            }
        }
        char buf[700];
        std::snprintf(buf, sizeof(buf), "diffs=%d/%d first: %s", Diffs, Tested, FirstDiff.c_str());
        Case("R7_differential_bounded_vs_unbounded_bits", Diffs > 0, buf);
    }
    // ---- R8: bound honored always (sanity: resident never exceeds bound) ----
    {
        FCascade G(4, 23); G.Resize(300); G.SetResidentBound(5);
        for (int i = 1; i < 200; ++i) G.Connect(0, i);
        G.Request(0, 1, 23);
        size_t MaxR = 0; int Guard = 0;
        while ((G.Residents() || G.Missing()) && Guard++ < 100000) { G.Drain(3); MaxR = std::max(MaxR, G.Residents()); }
        bool ok = (MaxR <= 5);
        char buf[200];
        std::snprintf(buf, sizeof(buf), "max_residents=%zu bound=5 drained=%llu", MaxR, (unsigned long long)G.DrainedCount());
        // Print as PASS-like sanity (not a defect)
        std::printf("%s R8_bound_always_honored | %s\n", ok ? "OK" : "VIOLATION", buf);
    }
    // ---- R9: identity invariant under re-admission and cycles ----
    {
        FCascade G(4, 29); G.Resize(8); G.SetResidentBound(3);
        G.Connect(0,1); G.Connect(1,2); G.Connect(2,0); G.Connect(2,3);
        G.Request(0, 1, 29);
        int Guard = 0;
        while ((G.Residents() || G.Missing()) && Guard++ < 10000) G.Drain(2);
        G.Request(0, 2, 29); G.Request(0, 2, 29); G.Request(0, 1, 28);
        while ((G.Residents() || G.Missing()) && Guard++ < 20000) G.Drain(2);
        const auto S = G.GetStats();
        const uint64_t Sum = S.Accepted + S.Repeats + S.Stale + S.Invalid + S.RefusedBackpressure;
        bool ok = (Sum == S.Requests);
        char buf[256];
        std::snprintf(buf, sizeof(buf), "requests=%llu accepted=%llu repeats=%llu stale=%llu invalid=%llu refused=%llu",
            (unsigned long long)S.Requests, (unsigned long long)S.Accepted, (unsigned long long)S.Repeats,
            (unsigned long long)S.Stale, (unsigned long long)S.Invalid, (unsigned long long)S.RefusedBackpressure);
        std::printf("%s R9_counter_identity | %s\n", ok ? "OK" : "VIOLATION", buf);
    }
    // ---- R10: default OFF unchanged (no bound) ----
    {
        FCascade G(4, 31); G.Resize(5000);
        int Ref = 0; for (int i = 0; i < 5000; ++i) if (!G.Request(i, 1, 31)) ++Ref;
        bool ok = (G.GetResidentBound() == 0 && G.GetBacklogCap() == 0 && Ref == 0 && G.Backlog() == 5000);
        char buf[200];
        std::snprintf(buf, sizeof(buf), "bound=%zu cap=%zu refused=%d backlog=%zu",
            G.GetResidentBound(), G.GetBacklogCap(), Ref, G.Backlog());
        std::printf("%s R10_default_off_unbounded | %s\n", ok ? "OK" : "VIOLATION", buf);
    }
    std::printf("SUMMARY confirmed=%d not_reproduced=%d\n", Confirmed, NotRepro);
    return 0;
}
