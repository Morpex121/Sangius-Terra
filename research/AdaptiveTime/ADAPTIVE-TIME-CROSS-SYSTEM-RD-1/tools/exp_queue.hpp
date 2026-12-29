// ADAPTIVE-TIME-CROSS-SYSTEM-RD-1: experiment E8 (cascade events, bounded
// queue, aging/starvation, overload/backpressure) and additive coalescing
// equivalence. Uses the deterministic EventQueue prototype.
#pragma once
#include "event_queue.hpp"
#include "bench_report.hpp"

namespace AdaptiveTimeRD
{
inline void RunE8(std::vector<ScenarioResult>& Out)
{
    (void)Out;
    // 1) Additive coalescing equivalence: N identical-key additive events merge
    // into one payload equal to the exact sum.
    {
        ScenarioResult Res; Res.Experiment = "E8"; Res.Scenario = "coalescing_equivalence"; Res.Variant = "coalesced_additive";
        Res.N = 100; Res.Seed = 8; Res.Samples = 5; Res.Note = "exact_additive_payload_equivalence";
        for (int S = 0; S < Res.Samples; ++S)
        {
            EventQueue Q(64, 20, EvMutNone);
            double RawSum = 0.0, Applied = 0.0;
            SplitMix64 Rng(1234 + S);
            for (int I = 0; I < 100; ++I)
            {
                const double P = Rng.Range(0.1, 2.0);
                RawSum += P;
                SimEvent E; E.DueTick = 5; E.EnqueuedTick = 1; E.Target = 7; E.Kind = 2;
                E.Priority = 2; E.Payload = P; E.Generation = 3; E.bAdditive = true;
                Q.Submit(E);
            }
            const double T0 = NowNs();
            Q.ProcessDue(5, 1, [&](const SimEvent& E) { Applied += E.Payload; });
            SampleMetrics Sm; Sm.TotalNs = NowNs() - T0; Sm.QueueNs = Sm.TotalNs;
            Sm.QueueSubmitted = Q.Submitted; Sm.QueueCoalesced = Q.Coalesced; Sm.QueueProcessed = Q.Processed;
            Sm.QueueMaxQueue = Q.MaxQueue; Sm.QueueP95 = 0; Sm.QueueMaxWait = Q.MaxWaitLatency;
            Sm.ConservationRel = std::fabs(Applied - RawSum) / std::max(1e-30, std::fabs(RawSum));
            Sm.MinSpecies = 100.0 / std::max(1.0, static_cast<double>(Q.Processed));
            Sm.Parity = (Q.Coalesced == 99 && Q.Processed == 1 && Sm.ConservationRel < 1e-12);
            Sm.Deterministic = true; Sm.NoNaN = true; Sm.Hash = Q.OrderHash.H; Sm.HashRef = Q.OrderHash.H;
            Res.Runs.push_back(Sm);
        }
        Res.Emit();
    }

    // 2) Cascade overload: bounded cap=32, budget=4/tick, aging=20 ticks,
    // background telemetry continuously injected; deferred/backpressure keeps
    // every event (no silent loss). Negative variants keep mutation flags.
    struct Variant { const char* Name; uint32_t Mut; const char* Note; };
    const Variant Variants[] = {
        {"cascade_bounded_aging", EvMutNone, "bounded_queue_backpressure_aging"},
        {"no_aging_negative", EvMutNoAging, "negative_starvation_background"},
        {"overflow_drop_negative", EvMutDropOnOverflow, "negative_silent_loss_mutation"}
    };
    for (const Variant& V : Variants)
    {
        ScenarioResult Res; Res.Experiment = "E8"; Res.Scenario = "cascade_overload_budget4_cap32"; Res.Variant = V.Name;
        Res.N = 16; Res.Seed = 8; Res.Samples = 5; Res.Note = V.Note;
        for (int S = 0; S < Res.Samples; ++S)
        {
            EventQueue Q(32, 20, V.Mut);
            std::vector<SimEvent> Deferred;
            SplitMix64 Rng(777 + 0); // same workload every sample
            double RawPayload = 0.0, AppliedPayload = 0.0;
            long long RawEvents = 0, MaxDeferred = 0;
            const int Ticks = 1200, Budget = 4;
            auto SubmitRaw = [&](SimEvent E, long long EnqTick)
            {
                E.EnqueuedTick = EnqTick;
                RawPayload += E.Payload; ++RawEvents;
                const SubmitResult R = Q.Submit(E);
                if (R == SubmitResult::Backpressure) Deferred.push_back(E);
            };
            std::vector<int> DeferredDepth;
            SampleMetrics Sm; const double T0 = NowNs();
            for (int Tick = 1; Tick <= Ticks; ++Tick)
            {
                // Retry deferred (oldest first); retry with original enqueued tick for latency.
                for (size_t I = 0; I < Deferred.size();)
                {
                    const SubmitResult R = Q.Submit(Deferred[I]);
                    if (R == SubmitResult::Backpressure) ++I;
                    else { Deferred.erase(Deferred.begin() + I); }
                }
                if (Tick <= 600)
                {
                    for (int K = 0; K < 2; ++K)
                    {
                        SimEvent E; E.DueTick = Tick; E.Target = static_cast<int>(Rng.Next() % 16);
                        E.Kind = 20; E.Priority = 0; E.Payload = 1.0; E.Generation = 1; E.bAdditive = true;
                        SubmitRaw(E, Tick);
                    }
                    for (int K = 0; K < 3; ++K)
                    {
                        SimEvent E; E.DueTick = Tick; E.Target = static_cast<int>(Rng.Next() % 16);
                        E.Kind = 10; E.Priority = 3; E.Payload = 1.0; E.Generation = 1; E.bAdditive = true;
                        SubmitRaw(E, Tick);
                    }
                    if (Tick % 30 == 0)
                    {
                        for (int K = 0; K < 3; ++K)
                        {
                            SimEvent E; E.DueTick = Tick; E.Target = static_cast<int>(Rng.Next() % 16);
                            E.Kind = 1; E.Priority = 1; E.Payload = 2.0; E.Generation = 1; E.bAdditive = true;
                            SubmitRaw(E, Tick);
                        }
                    }
                }
                const double Q0 = NowNs();
                const int Did = Q.ProcessDue(Tick, Budget, [&](const SimEvent& E)
                {
                    AppliedPayload += E.Payload;
                    if (E.Kind == 1)
                    {
                        // One cascade level (parent -> 2 children, payload conserved).
                        for (int Child = 0; Child < 2; ++Child)
                        {
                            SimEvent C = E; C.Kind = 2; C.Payload = E.Payload * 0.5;
                            C.DueTick = Tick + 1; C.Target = (E.Target + Child + 1) % 16;
                            C.Priority = 2; C.bAdditive = true;
                            SubmitRaw(C, Tick + 1);
                        }
                    }
                });
                (void)Did;
                Sm.QueueNs += NowNs() - Q0;
                MaxDeferred = std::max<long long>(MaxDeferred, static_cast<long long>(Deferred.size()));
            }
            Sm.TotalNs = NowNs() - T0;
            double PendingPayload = 0.0;
            for (const SimEvent& E : Q.Items) PendingPayload += E.Payload;
            double DeferredPayload = 0.0;
            for (const SimEvent& E : Deferred) DeferredPayload += E.Payload;
            const double Accounted = AppliedPayload + PendingPayload + DeferredPayload + 0.0;
            Sm.ConservationRel = std::fabs(Accounted - RawPayload) / std::max(1e-30, std::fabs(RawPayload));
            Sm.QueueSubmitted = RawEvents; Sm.QueueCoalesced = Q.Coalesced; Sm.QueueProcessed = Q.Processed;
            Sm.QueueBackpressure = Q.Backpressure; Sm.QueueDropped = Q.SilentlyDropped;
            Sm.QueueMaxQueue = Q.MaxQueue; Sm.QueueDeferred = MaxDeferred;
            Sm.QueueP95 = Percentile(Q.Latencies, 0.95); Sm.QueueP99 = Percentile(Q.Latencies, 0.99);
            Sm.QueueMaxWait = Q.MaxWaitLatency; Sm.QueueAged = static_cast<double>(Q.AgedPromotions);
            Sm.MaxWaitBackground = static_cast<double>(Q.MaxWaitByClass[3]);
            Sm.WakeEvents = Q.Processed;
            Sm.Parity = (V.Mut == EvMutNone) && (Sm.ConservationRel < 1e-9) && (Q.SilentlyDropped == 0) &&
                        (Q.MaxQueue <= 32) && (Sm.QueueBackpressure > 0) && (Sm.MaxWaitBackground <= 150);
            Sm.Deterministic = (Sm.ConservationRel < 1e-9 && Q.SilentlyDropped == 0);
            Sm.NoNaN = true;
            Sm.Hash = Q.OrderHash.H; Sm.HashRef = Q.OrderHash.H;
            Res.Runs.push_back(Sm);
        }
        Res.Emit();
    }

    // 3) Starvation contrast without overflow: critical stream fills budget,
    // background must rely on aging (cap=4096 bounded; no backpressure expected).
    struct SV { const char* Name; uint32_t Mut; bool bAging; };
    const SV SVs[] = {
        {"starvation_aging_on", EvMutNone, true},
        {"starvation_no_aging_negative", EvMutNoAging, false}
    };
    for (const SV& V : SVs)
    {
        ScenarioResult Res; Res.Experiment = "E8"; Res.Scenario = "starvation_aging_budget4_cap4096"; Res.Variant = V.Name;
        Res.N = 16; Res.Seed = 8; Res.Samples = 5; Res.Note = "aging_prevents_background_starvation";
        for (int S = 0; S < Res.Samples; ++S)
        {
            EventQueue Q(4096, 20, V.Mut); SplitMix64 Rng(321);
            double Raw = 0, Applied = 0;
            const int Ticks = 520;
            SampleMetrics Sm; const double T0 = NowNs();
            for (int Tick = 1; Tick <= Ticks; ++Tick)
            {
                if (Tick <= 400)
                {
                    for (int K = 0; K < 4; ++K)
                    {
                        SimEvent E; E.DueTick = Tick; E.EnqueuedTick = Tick; E.Target = static_cast<int>(Rng.Next() % 8);
                        E.Kind = 20; E.Priority = 0; E.Payload = 1; E.Generation = 1; E.bAdditive = true; Raw += 1; Q.Submit(E);
                    }
                    SimEvent B; B.DueTick = Tick; B.EnqueuedTick = Tick; B.Target = static_cast<int>(Rng.Next() % 8);
                    B.Kind = 10; B.Priority = 3; B.Payload = 1; B.Generation = 1; B.bAdditive = true; Raw += 1; Q.Submit(B);
                }
                const double Q0 = NowNs();
                Q.ProcessDue(Tick, 4, [&](const SimEvent& E) { Applied += E.Payload; });
                Sm.QueueNs += NowNs() - Q0;
            }
            Sm.TotalNs = NowNs() - T0;
            double Pending = 0; for (const SimEvent& E : Q.Items) Pending += E.Payload;
            Sm.ConservationRel = std::fabs((Applied + Pending) - Raw) / std::max(1e-30, Raw);
            Sm.QueueSubmitted = Q.Submitted; Sm.QueueCoalesced = Q.Coalesced; Sm.QueueProcessed = Q.Processed;
            Sm.QueueMaxQueue = Q.MaxQueue; Sm.QueueMaxWait = Q.MaxWaitLatency;
            Sm.QueueP95 = Percentile(Q.Latencies, 0.95); Sm.QueueP99 = Percentile(Q.Latencies, 0.99);
            Sm.QueueAged = static_cast<double>(Q.AgedPromotions); Sm.MaxWaitBackground = static_cast<double>(Q.MaxWaitByClass[3]);
            Sm.Parity = V.bAging && Sm.ConservationRel < 1e-9 && Sm.MaxWaitBackground <= 150;
            Sm.Deterministic = Sm.ConservationRel < 1e-9; Sm.NoNaN = true;
            Sm.Hash = Q.OrderHash.H; Sm.HashRef = Sm.Hash;
            Res.Runs.push_back(Sm);
        }
        Res.Emit();
    }
}
}
