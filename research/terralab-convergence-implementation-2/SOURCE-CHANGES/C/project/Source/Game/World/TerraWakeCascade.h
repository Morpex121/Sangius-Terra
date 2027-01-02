#pragma once
#include <vector>
#include <deque>
#include <cstdint>
#include <cstddef>
#include <algorithm>
#include <utility>
namespace TerraActivity
{
    // DESIGN-FREEZE-2 activity 1.0.0. State is local to one event on one owner.
    enum EChannel : uint8_t { Mechanical=1,Thermal=2,Electric=4,Magnetic=8,
        Chemical=16,Phase=32,Structural=64,Field=128 };

    // Additive observability (candidate, no behaviour change when unused).
    // Invariant: Requests == Accepted + Repeats + Stale + Invalid + RefusedBackpressure.
    // Accepted counts calls that added at least one new bit; Repeats the idempotent ones.
    struct FCascadeStats
    {
        uint64_t Requests=0;
        uint64_t Accepted=0;
        uint64_t Repeats=0;
        uint64_t Stale=0;                 // Generation != Epoch
        uint64_t Invalid=0;               // zero mask or Id outside Resize
        uint64_t RefusedBackpressure=0;   // external entry refused by explicit cap
        uint64_t PropagationBypassedCap=0;// cascade entry admitted past the external cap (legacy mode)
        uint64_t Distinct=0;              // unique ids ever accepted
        uint64_t Drained=0;               // service events
        uint64_t MaxBacklog=0;
        uint64_t RefusedShrink=0;         // Resize shrink refused while work is pending
        uint64_t ServiceTicks=0;          // Drain() invocations (monotonic service clock)
        uint64_t MaxResidents=0;          // peak Ready+Overflow entries (bounded by ResidentBound)
    };

    // Game-thread barrier. Capacity bounds the hot queue, not the number
    // of requests that can be accepted. Each bit crosses each vertex once.
    //
    // IMP2-01C candidate (C owns scheduler). Two independent, opt-in bounds:
    //  * SetExternalAdmissionCap(N) / legacy SetBacklogCap(N): refuses NEW external
    //    requests with counted backpressure once Backlog()>=N. It is NOT a bound on
    //    Backlog(): in legacy mode (ResidentBound==0) cascade arrivals bypass it and
    //    are counted in PropagationBypassedCap. Kept for compatibility.
    //  * SetResidentBound(N) (default 0 = OFF, production cap NOT enabled): a REAL
    //    bound on every resident queue structure. Ready+Overflow hold at most N
    //    entries (MaxResidents<=N). A served vertex whose fan-out does not fit is
    //    kept in the frontier as a RESUMABLE CURSOR (one resident entry, EdgeCursor
    //    into its adjacency list); it admits edges one at a time as slots free and
    //    is never dropped. Deferred edges are visible via DeferredEdges() and are
    //    NOT counted as accepted. No other container grows with work: Pending/Seen
    //    are the fixed vertex set (Resize), Edges the fixed graph; in bounded mode
    //    the admission-order age deque is not used (OldestPendingAge scans at most
    //    N frontier entries).
    //  * Pending debt (Missing) is unique pending ids, NOT lost targets. In bounded
    //    mode a full frontier refuses EXTERNAL entries only (RefusedBackpressure);
    //    cascade arrivals are deferred in the cursor, never refused/lost.
    // IMP2-02C: honest per-structure byte accounting (payload bytes; deque/allocator
    // block overhead is NOT included and is stated in LIMITATIONS.md). All fields are
    // O(1) to compute except Edges which walks V vectors (V fixed by Resize).
    struct FMemoryReport
    {
        uint64_t FixedArrayBytes=0;   // Pending/Seen/PendingSince/PendingTick/ResumeBits/ResumeCursor/bResume
        uint64_t EdgeBytes=0;         // Edges adjacency payload (std::vector headers + capacity*4)
        uint64_t QueueBytes=0;        // Ready+Overflow payload: entries*sizeof(FEntry)
        uint64_t ResumeQueueBytes=0;  // ResumeList payload: entries*sizeof(int32_t)
        uint64_t OrderQueueBytes=0;   // legacy Order deque payload (only when ResidentBound==0)
        uint64_t QueueEntries=0;
        uint64_t ResumeQueueEntries=0;
        uint64_t OrderQueueEntries=0;
        uint64_t DeferredEdges=0;     // remaining edges behind cursors (0 bytes extra: read from Edges)
        uint64_t TotalEdges=0;        // sum of adjacency sizes (fixed by Connect/Resize)
        uint64_t Total() const { return FixedArrayBytes+EdgeBytes+QueueBytes+ResumeQueueBytes+OrderQueueBytes; }
    };

    class FCascade
    {
        struct FEntry
        {
            int32_t Id=0;
            uint64_t Seq=0;
            uint64_t Tick=0;
            uint8_t Bits=0;      // snapshot of bits being propagated (bServed only)
            uint32_t Cursor=0;   // next out-edge index (resumable cursor)
            bool bServed=false;  // bits delivered; entry is expanding its edges
        };
        std::vector<std::vector<int32_t>> Edges;
        std::vector<uint8_t> Pending,Seen;
        std::deque<FEntry> Ready,Overflow;
        std::vector<uint64_t> PendingSince;
        std::vector<uint64_t> PendingTick;
        // Bounded mode: resume state per vertex (fixed by Resize, independent of work).
        std::vector<uint8_t> ResumeBits;
        std::vector<uint32_t> ResumeCursor;
        std::vector<uint8_t> bResume;
        // IMP2-04C: per-vertex resume timestamps (fixed by Resize; age in ticks/seq, NOT seconds).
        std::vector<uint64_t> ResumeTick,ResumeSeq;
        std::deque<int32_t> ResumeList;
        mutable std::deque<std::pair<uint64_t,int32_t>> Order; // legacy mode admission order
        size_t Capacity;
        uint64_t Epoch;
        size_t BacklogCap=0;    // legacy external-only cap, 0 = unbounded
        size_t ResidentBound=0; // real bound on Ready+Overflow entries, 0 = OFF (default)
        uint64_t Seq=0;         // admissions (new queue entries)
        uint64_t Tick=0;        // service ticks (Drain calls)
        uint64_t SeenTargets=0;
        uint64_t PendingUnique=0; // ids with Pending[Id]!=0 (debt)
        uint64_t MaxPerDrain=0;   // bounded services/tick evidence (services only)
        uint64_t MaxAcceptedHit=0; // IMP2-04C: enqueue work per Drain = Accepted delta (honest bound)
        size_t BudgetCap=0;       // 0 = caller Budget governs; N = Drain performs <=N services
        FCascadeStats Stats;

        size_t ResidentCount() const { return Ready.size()+Overflow.size(); }

        // True when an edge arrival for J with Bits can be admitted without exceeding
        // the resident bound (coalescing into an already-pending id needs no slot).
        bool CanAdmit(int32_t J,uint8_t Bits) const
        {
            if(size_t(J)>=Pending.size() || !Bits) return true;      // will be counted Invalid, no slot
            if(uint8_t(Bits & ~(Seen[J]|Pending[J]))==0) return true; // repeat, no slot
            if(Pending[J]) return true;                               // coalesce, no slot
            return !ResidentBound || ResidentCount()<ResidentBound;
        }

        bool Enqueue(int32_t Id,uint8_t Mask,uint64_t Generation,bool FromCascade)
        {
            ++Stats.Requests;
            if(Generation!=Epoch) { ++Stats.Stale; return false; }
            if(size_t(Id)>=Pending.size() || !Mask) { ++Stats.Invalid; return false; }
            const auto Added=uint8_t(Mask & ~(Seen[Id]|Pending[Id]));
            if(!Added) { ++Stats.Repeats; return true; }
            if(!Pending[Id])
            {
                if(BacklogCap && Backlog()>=BacklogCap)
                {
                    if(!FromCascade) { ++Stats.RefusedBackpressure; return false; }
                    if(!ResidentBound) ++Stats.PropagationBypassedCap; // legacy external-cap bypass
                }
                if(ResidentBound && ResidentCount()>=ResidentBound)
                {
                    // Only external entries reach here (cursor checks CanAdmit first):
                    // explicit backpressure, caller retains and re-posts.
                    ++Stats.RefusedBackpressure;
                    return false;
                }
                ++Seq;
                FEntry E; E.Id=Id; E.Seq=Seq; E.Tick=Tick;
                if(ResidentBound) Ready.push_back(E); // bounded mode: single FIFO frontier
                else if(Overflow.empty() && Ready.size()<Capacity) Ready.push_back(E);
                else Overflow.push_back(E);
                if(!ResidentBound)
                {
                    PendingSince[Id]=Seq;
                    PendingTick[Id]=Tick;
                    Order.emplace_back(Seq,Id);
                }
                ++PendingUnique;
                if(!Seen[Id]) ++Stats.Distinct;
                if(ResidentCount()>Stats.MaxResidents) Stats.MaxResidents=ResidentCount();
            }
            Pending[Id]|=Added;
            ++Stats.Accepted;
            Stats.MaxBacklog=std::max<uint64_t>(Stats.MaxBacklog,uint64_t(Backlog()));
            return true;
        }

        // Bounded mode: admit as many out-edges of vertex V as fit in the queue.
        // Remaining edges stay in fixed per-vertex ResumeCursor/ResumeBits and V is
        // put on ResumeList; a later Drain (after a slot frees) continues. Never dropped.
        void ExpandVertex(int32_t V,uint8_t Bits,uint32_t& Cursor)
        {
            const std::vector<int32_t>& Out=Edges[V];
            while(Cursor<Out.size())
            {
                const int32_t J=Out[Cursor];
                if(!CanAdmit(J,Bits)) break;
                ++Cursor;
                Enqueue(J,Bits,Epoch,true);
            }
            if(Cursor<Out.size())
            {
                if(!bResume[V])
                {
                    bResume[V]=1; ResumeBits[V]=Bits; ResumeCursor[V]=Cursor; ResumeList.push_back(V);
                    ResumeTick[V]=Tick; ResumeSeq[V]=Seq;
                }
                else
                {
                    // IMP2-04C (B P0-1): re-admission with new bits must NOT be dropped.
                    // Merge pending bits; cursor stays where the walk stopped.
                    ResumeBits[V]=uint8_t(ResumeBits[V]|Bits);
                    ResumeCursor[V]=Cursor;
                }
            }
            else { bResume[V]=0; ResumeBits[V]=0; ResumeCursor[V]=0; }
        }
        void TryResume()
        {
            while(!ResumeList.empty() && (!ResidentBound || Residents()<ResidentBound))
            {
                const int32_t V=ResumeList.front(); ResumeList.pop_front();
                if(!bResume[V]) continue;
                uint32_t Cur=ResumeCursor[V];
                ExpandVertex(V,ResumeBits[V],Cur);
                if(!bResume[V]) { ResumeBits[V]=0; ResumeCursor[V]=0; }
                else { ResumeCursor[V]=Cur; ResumeList.push_back(V); }
            }
        }
    public:
        explicit FCascade(size_t Cap,uint64_t Generation):Capacity(std::max(size_t(1),Cap)),Epoch(Generation){}
        // Growing is always allowed. A shrink while work is pending is refused and
        // counted (RefusedShrink): queued ids are never indexed out of range.
        bool Resize(size_t N)
        {
            if(N<Pending.size() && (Backlog()!=0 || PendingUnique!=0 || !ResumeList.empty()))
            {
                ++Stats.RefusedShrink;
                return false;
            }
            Edges.resize(N);
            Pending.resize(N);
            Seen.resize(N);
            PendingSince.resize(N);
            PendingTick.resize(N);
            ResumeBits.resize(N);
            ResumeCursor.resize(N);
            bResume.resize(N);
            ResumeTick.resize(N);
            ResumeSeq.resize(N);
            return true;
        }
        bool Connect(int32_t From,int32_t To)
        {
            if(size_t(From)>=Edges.size() || size_t(To)>=Edges.size()) return false;
            Edges[From].push_back(To);
            return true;
        }
        // 0 = unbounded (default, production cap OFF). Legacy external-only cap:
        // refuses new EXTERNAL entries explicitly once Backlog()>=Cap; cascade
        // arrivals bypass it in legacy mode (counted in PropagationBypassedCap).
        void SetExternalAdmissionCap(size_t Cap) { BacklogCap=Cap; }
        void SetBacklogCap(size_t Cap) { BacklogCap=Cap; } // legacy alias
        size_t GetBacklogCap() const { return BacklogCap; }
        // 0 = OFF (default). N>0 bounds Ready+Overflow to at most N resident entries.
        void SetResidentBound(size_t N) { ResidentBound=N; }
        size_t GetResidentBound() const { return ResidentBound; }
        bool Request(int32_t Id,uint8_t Mask,uint64_t Generation)
        {
            return Enqueue(Id,Mask,Generation,false);
        }
        size_t Backlog() const { return Ready.size()+Overflow.size(); }
        size_t Residents() const { return Ready.size()+Overflow.size(); }
        // IMP2-04C (B P1-1): edges deferred behind per-vertex resume cursors.
        // Computed from the fixed resume arrays (O(V), no allocation). bServed was
        // never assigned in 02C, so the old Ready-scan was structurally 0 (vacuous).
        uint64_t DeferredEdges() const
        {
            uint64_t D=0;
            for(size_t V=0;V<bResume.size();++V)
                if(bResume[V]) D+=uint64_t(Edges[V].size()-ResumeCursor[V]);
            return D;
        }
        // Number of vertices with unfinished deferred edges (resume debt, NOT lost work).
        uint64_t ResumeDebtCount() const
        {
            uint64_t C=0;
            for(size_t V=0;V<bResume.size();++V) if(bResume[V]) ++C;
            return C;
        }
        uint64_t TotalOutstanding() const { return uint64_t(Backlog())+DeferredEdges(); }
        void Drain(size_t Budget,std::vector<int32_t>* OutOrder=nullptr)
        {
            if(BudgetCap && Budget>BudgetCap) Budget=BudgetCap;
            ++Tick;
            ++Stats.ServiceTicks;
            const uint64_t DrainedBefore=Stats.Drained;
            const uint64_t AcceptedBefore=Stats.Accepted;
            if(!ResidentBound)
            {
                // Legacy path (unchanged behaviour for existing tests).
                while(Budget && Backlog())
                {
                    if(Ready.empty())
                    {
                        const size_t N=std::min(Capacity,Overflow.size());
                        for(size_t I=0;I<N;++I) { Ready.push_back(Overflow.front()); Overflow.pop_front(); }
                    }
                    FEntry E=Ready.front();
                    Ready.pop_front();
                    const int32_t I=E.Id;
                    if(size_t(I)>=Pending.size()) continue; // defensive; refused shrink keeps size
                    const auto Bits=Pending[I];
                    if(!Bits) continue;
                    Pending[I]=0;
                    if(PendingUnique) --PendingUnique;
                    if(!Seen[I]) ++SeenTargets;
                    Seen[I]|=Bits;
                    PendingSince[I]=0;
                    PendingTick[I]=0;
                    ++Stats.Drained;
                    if(OutOrder) OutOrder->push_back(I);
                    for(auto J:Edges[I]) Enqueue(J,Bits,Epoch,true);
                    --Budget;
                }
                const uint64_t Done=Stats.Drained-DrainedBefore;
                if(Done>MaxPerDrain) MaxPerDrain=Done;
                const uint64_t Work=Stats.Accepted-AcceptedBefore;
                if(Work>MaxAcceptedHit) MaxAcceptedHit=Work;
                return;
            }
            // Bounded path: the queue holds at most ResidentBound pending vertices.
            // A served vertex with remaining edges is kept in fixed per-vertex resume
            // state (ResumeList) and continued as soon as a queue slot frees.
            while(Budget && (Residents() || !ResumeList.empty()))
            {
                TryResume();
                if(!Residents()) break;
                const int32_t I=Ready.front().Id;
                Ready.pop_front();
                const uint8_t Bits=Pending[I];
                Pending[I]=0;
                if(Bits)
                {
                    if(PendingUnique) --PendingUnique;
                    if(!Seen[I]) ++SeenTargets;
                    Seen[I]|=Bits;
                }
                ++Stats.Drained;
                if(OutOrder) OutOrder->push_back(I);
                --Budget;
                uint32_t Cur=0;
                // IMP2-04C (B P0-1): a vertex re-admitted while a stale resume exists
                // walks Bits|ResumeBits from cursor 0 (re-walk; re-enqueues count as Repeats).
                const uint8_t WalkBits = bResume[I] ? uint8_t(Bits|ResumeBits[I]) : Bits;
                if(bResume[I]) { ResumeCursor[I]=0; }
                ExpandVertex(I,WalkBits,Cur);
                TryResume();
            }
            const uint64_t Done=Stats.Drained-DrainedBefore;
            if(Done>MaxPerDrain) MaxPerDrain=Done;
            const uint64_t Work=Stats.Accepted-AcceptedBefore;
            if(Work>MaxAcceptedHit) MaxAcceptedHit=Work;
        }
        uint8_t Mask(int32_t Id) const { return size_t(Id)<Seen.size()?Seen[Id]:0; }
        const FCascadeStats& GetStats() const { return Stats; }
        // Pending debt: unique ids accepted but not yet served. NOT a count of lost
        // targets; a re-admitted new bit after a drain is counted again here.
        uint64_t Missing() const { return PendingUnique; }
        // Logical age of the oldest pending id: max(admission-sequence age,
        // service-tick age). Monotonic on Drain() calls even with no new admissions.
        // Units are sequence/tick steps, NOT seconds.
        // LEGACY MIXED-UNIT alias (kept for older tests; max of tick-age and seq-age).
        // Prefer OldestPendingAgeTicks()/OldestPendingAgeSeq() (IMP2-04C).
        uint64_t OldestPendingAge() const
        {
            if(ResidentBound) return std::max(OldestPendingAgeTicks(),OldestPendingAgeSeq());
            while(!Order.empty())
            {
                const auto& F=Order.front();
                const int32_t Id=F.second;
                if(size_t(Id)>=Pending.size() || !Pending[Id] || PendingSince[Id]!=F.first) Order.pop_front();
                else break;
            }
            if(Order.empty()) return 0;
            const int32_t Id=Order.front().second;
            const uint64_t ByAdmission = Seq>PendingSince[Id] ? Seq-PendingSince[Id] : 0;
            const uint64_t ByTick = Tick>PendingTick[Id] ? Tick-PendingTick[Id] : 0;
            return std::max(ByAdmission,ByTick);
        }
        // IMP2-02C: age components are reported separately and are NOT seconds.
        // Ticks = Drain() invocations (service clock); Seq = admissions (new entries).
        uint64_t OldestPendingAgeTicks() const
        {
            if(ResidentBound)
            {
                uint64_t Best=0;
                for(const FEntry& E : Ready) { const uint64_t A=Tick>E.Tick?Tick-E.Tick:0; if(A>Best) Best=A; }
                // IMP2-04C (B P1-3): deferred resume work is aged too (fixed bResume array, O(V)).
                for(size_t V=0;V<bResume.size();++V) if(bResume[V]) { const uint64_t A=Tick>ResumeTick[V]?Tick-ResumeTick[V]:0; if(A>Best) Best=A; }
                return Best;
            }
            while(!Order.empty())
            {
                const auto& F=Order.front(); const int32_t Id=F.second;
                if(size_t(Id)>=Pending.size() || !Pending[Id] || PendingSince[Id]!=F.first) Order.pop_front();
                else break;
            }
            if(Order.empty()) return 0;
            const int32_t Id=Order.front().second;
            return Tick>PendingTick[Id] ? Tick-PendingTick[Id] : 0;
        }
        uint64_t OldestPendingAgeSeq() const
        {
            if(ResidentBound)
            {
                uint64_t Best=0;
                for(const FEntry& E : Ready) { const uint64_t A=Seq>E.Seq?Seq-E.Seq:0; if(A>Best) Best=A; }
                for(size_t V=0;V<bResume.size();++V) if(bResume[V]) { const uint64_t A=Seq>ResumeSeq[V]?Seq-ResumeSeq[V]:0; if(A>Best) Best=A; }
                return Best;
            }
            while(!Order.empty())
            {
                const auto& F=Order.front(); const int32_t Id=F.second;
                if(size_t(Id)>=Pending.size() || !Pending[Id] || PendingSince[Id]!=F.first) Order.pop_front();
                else break;
            }
            if(Order.empty()) return 0;
            const int32_t Id=Order.front().second;
            return Seq>PendingSince[Id] ? Seq-PendingSince[Id] : 0;
        }
        // IMP2-02C: byte accounting of every resident structure (see FMemoryReport).
        FMemoryReport MemoryReport() const
        {
            FMemoryReport R;
            R.FixedArrayBytes = uint64_t(Pending.size())*sizeof(uint8_t)
                + uint64_t(Seen.size())*sizeof(uint8_t)
                + uint64_t(PendingSince.size())*sizeof(uint64_t)
                + uint64_t(PendingTick.size())*sizeof(uint64_t)
                + uint64_t(ResumeBits.size())*sizeof(uint8_t)
                + uint64_t(ResumeCursor.size())*sizeof(uint32_t)
                + uint64_t(bResume.size())*sizeof(uint8_t)
                + uint64_t(ResumeTick.size())*sizeof(uint64_t)
                + uint64_t(ResumeSeq.size())*sizeof(uint64_t);
            R.EdgeBytes = uint64_t(Edges.size())*sizeof(std::vector<int32_t>);
            for(const auto& V : Edges) { R.EdgeBytes += uint64_t(V.capacity())*sizeof(int32_t); R.TotalEdges += V.size(); }
            R.QueueEntries = uint64_t(Ready.size()+Overflow.size());
            R.QueueBytes = R.QueueEntries*uint64_t(sizeof(FEntry));
            R.ResumeQueueEntries = uint64_t(ResumeList.size());
            R.ResumeQueueBytes = R.ResumeQueueEntries*uint64_t(sizeof(int32_t));
            R.OrderQueueEntries = uint64_t(Order.size());
            R.OrderQueueBytes = R.OrderQueueEntries*uint64_t(sizeof(std::pair<uint64_t,int32_t>));
            R.DeferredEdges = DeferredEdges();
            return R;
        }
        // IMP2-02C invariant: every Distinct id is either served (Seen!=0) or pending
        // (Pending!=0). Returns the count of violations over the fixed vertex set.
        uint64_t CountLostOrInconsistent() const
        {
            // IMP2-04C (B P1-2): a seen vertex may legitimately be re-admitted with NEW
            // bits. Violation = the SAME bit is both pending and already seen (bit-level).
            uint64_t Bad=0, PendingCount=0, Live=0;
            for(size_t I=0;I<Pending.size();++I)
            {
                if(uint8_t(Pending[I]&Seen[I])) ++Bad;
                if(Pending[I]) ++PendingCount;
                if(Pending[I]||Seen[I]) ++Live;
            }
            if(PendingCount!=PendingUnique) ++Bad;          // debt counter matches state
            if(Stats.Distinct!=Live) ++Bad;                 // Distinct == unique ids ever accepted
            if(SeenTargets>Live) ++Bad;
            return Bad;
        }
        uint64_t Sequence() const { return Seq; }
        uint64_t ServiceTicks() const { return Tick; }
        uint64_t DrainedCount() const { return Stats.Drained; }
        uint64_t DistinctCount() const { return Stats.Distinct; }
        uint64_t SeenCount() const { return SeenTargets; }
        // IMP2-02C: bounded work per tick is enforced by Drain(Budget); this reports the
        // max service events performed in any single Drain call so far.
        uint64_t MaxDrainedPerDrain() const { return MaxPerDrain; }
        uint64_t MaxAcceptedPerDrain() const { return MaxAcceptedHit; } // IMP2-04C: real enqueue work/tick
        uint64_t ServiceBudgetCap() const { return BudgetCap; }
        void SetServiceBudgetCap(size_t N) { BudgetCap=N; }
    };
}
