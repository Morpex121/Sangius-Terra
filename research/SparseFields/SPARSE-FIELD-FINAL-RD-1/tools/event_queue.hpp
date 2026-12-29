// SPARSE-FIELD-FINAL-RD-1: deterministic bounded event queue with (provenance:
// copied from ADAPTIVE-TIME-CROSS-SYSTEM-RD-1 commit 1ea59078, tools/event_queue.hpp)
// priority classes, aging (starvation guard), exact due ticks and additive
// coalescing. Mirrors concepts of SAR WorkScheduler (DRR/classes/aging) and
// production event/tick partitioning; not production code.
#pragma once
#include "common.hpp"

namespace AdaptiveTimeRD
{
enum EventMutation : uint32_t
{
    EvMutNone = 0,
    EvMutDropOnOverflow = 1u << 0,
    EvMutNoAging = 1u << 1,
    EvMutNonAdditiveCoalesce = 1u << 2, // overwrite payload instead of adding
    EvMutReverseOrder = 1u << 3,
    EvMutWrongDueTick = 1u << 4         // fire one tick late (bounded catch-up)
};

struct SimEvent
{
    long long Seq = 0;
    long long DueTick = 0;
    long long EnqueuedTick = 0;
    int Target = 0;
    int Kind = 0;
    int Priority = 2; // 0 critical .. 3 background
    double Payload = 0.0;
    uint64_t Generation = 0;
    bool bAdditive = true;
};

enum class SubmitResult { Accepted, Coalesced, Backpressure };

class EventQueue
{
public:
    explicit EventQueue(size_t InCap = 256, long long InAgingTicks = 40, uint32_t InMut = EvMutNone)
        : Cap(InCap), AgingTicks(InAgingTicks), Mut(InMut) {}

    SubmitResult Submit(SimEvent E)
    {
        ++Submitted;
        if (Mut & EvMutWrongDueTick) E.DueTick += 1;
        if (E.bAdditive && !(Mut & EvMutNonAdditiveCoalesce))
        {
            for (SimEvent& Q : Items)
            {
                if (Q.Target == E.Target && Q.Kind == E.Kind && Q.DueTick == E.DueTick &&
                    Q.Priority == E.Priority && Q.Generation == E.Generation && Q.bAdditive)
                {
                    Q.Payload += E.Payload;
                    Q.EnqueuedTick = std::min(Q.EnqueuedTick, E.EnqueuedTick);
                    ++Coalesced;
                    return SubmitResult::Coalesced;
                }
            }
        }
        else if (E.bAdditive && (Mut & EvMutNonAdditiveCoalesce))
        {
            for (SimEvent& Q : Items)
            {
                if (Q.Target == E.Target && Q.Kind == E.Kind && Q.DueTick == E.DueTick &&
                    Q.Priority == E.Priority && Q.Generation == E.Generation)
                {
                    Q.Payload = E.Payload; // MUTATION: loses previous payload
                    ++Coalesced;
                    return SubmitResult::Coalesced;
                }
            }
        }
        if (Items.size() >= Cap)
        {
            if (Mut & EvMutDropOnOverflow)
            {
                ++SilentlyDropped;
                return SubmitResult::Accepted; // MUTATION: lies about acceptance
            }
            ++Backpressure;
            return SubmitResult::Backpressure;
        }
        E.Seq = NextSeq++;
        Items.push_back(E);
        return SubmitResult::Accepted;
    }

    int EffectivePriority(const SimEvent& E, long long Tick) const
    {
        if ((Mut & EvMutNoAging) || AgingTicks <= 0) return E.Priority;
        const long long Age = std::max(0LL, Tick - E.EnqueuedTick);
        const int Boost = static_cast<int>(Age / AgingTicks);
        return std::max(0, E.Priority - Boost);
    }

    // Returns number processed; leaves non-due and over-budget events queued.
    template <class Fn>
    int ProcessDue(long long Tick, int MaxPerTick, Fn&& Handle)
    {
        std::vector<size_t> Due;
        Due.reserve(Items.size());
        for (size_t I = 0; I < Items.size(); ++I)
            if (Items[I].DueTick <= Tick) Due.push_back(I);
        auto Order = [&](size_t A, size_t B)
        {
            const SimEvent& X = Items[A];
            const SimEvent& Y = Items[B];
            if (Mut & EvMutReverseOrder)
            {
                if (X.DueTick != Y.DueTick) return X.DueTick > Y.DueTick;
                return X.Seq > Y.Seq;
            }
            const int PX = EffectivePriority(X, Tick), PY = EffectivePriority(Y, Tick);
            if (PX != PY) return PX < PY;
            if (X.DueTick != Y.DueTick) return X.DueTick < Y.DueTick;
            return X.Seq < Y.Seq;
        };
        std::sort(Due.begin(), Due.end(), Order);
        const int Take = std::min<int>(MaxPerTick, static_cast<int>(Due.size()));
        std::vector<SimEvent> Selected;
        Selected.reserve(Take);
        std::vector<uint8_t> Remove(Items.size(), 0);
        for (int K = 0; K < Take; ++K)
        {
            const size_t Idx = Due[K];
            Selected.push_back(Items[Idx]);
            Remove[Idx] = 1;
        }
        std::vector<SimEvent> Remain;
        Remain.reserve(Items.size() - Take);
        for (size_t I = 0; I < Items.size(); ++I) if (!Remove[I]) Remain.push_back(Items[I]);
        Items.swap(Remain);
        for (const SimEvent& E : Selected)
        {
            const long long Lat = std::max(0LL, Tick - E.EnqueuedTick);
            MaxWaitLatency = std::max(MaxWaitLatency, Lat);
            MaxWaitByClass[std::max(0, std::min(3, E.Priority))] =
                std::max(MaxWaitByClass[std::max(0, std::min(3, E.Priority))], Lat);
            if (EffectivePriority(E, Tick) < E.Priority) ++AgedPromotions;
            OrderHash.MixInt(E.Seq); OrderHash.MixInt(E.Target); OrderHash.MixInt(E.Kind);
            OrderHash.MixDouble(E.Payload);
            Latencies.push_back(static_cast<double>(Lat));
            Handle(E);
            ++Processed;
        }
        MaxQueue = std::max<long long>(MaxQueue, static_cast<long long>(Items.size()));
        return Take;
    }

    size_t Size() const { return Items.size(); }
    const std::vector<SimEvent>& Pending() const { return Items; }
    void ResetStats()
    {
        Submitted = Coalesced = Processed = Backpressure = SilentlyDropped = AgedPromotions = 0;
        MaxQueue = 0; MaxWaitLatency = 0; OrderHash = StateHash();
        Latencies.clear(); MaxWaitByClass.fill(0);
    }

    size_t Cap = 256;
    long long AgingTicks = 40;
    uint32_t Mut = EvMutNone;
    std::vector<SimEvent> Items;
    long long NextSeq = 1;
    long long Submitted = 0, Coalesced = 0, Processed = 0, Backpressure = 0, SilentlyDropped = 0, AgedPromotions = 0;
    long long MaxQueue = 0, MaxWaitLatency = 0;
    StateHash OrderHash;
    std::vector<double> Latencies;
    std::array<long long, 4> MaxWaitByClass{0, 0, 0, 0};
};
}
