#pragma once
#include <vector>
#include <cstdint>
#include <cstddef>
#include <algorithm>
namespace TerraActivity
{
    // DESIGN-FREEZE-2 activity 1.0.0. State is local to one event on one owner.
    enum EChannel : uint8_t { Mechanical=1,Thermal=2,Electric=4,Magnetic=8,
        Chemical=16,Phase=32,Structural=64,Field=128 };

    // Game-thread barrier. Capacity bounds the hot queue, not the number
    // of requests that can be accepted. Each bit crosses each vertex once.
    struct FCascadeStats
    {
        uint64_t Requests=0, Unique=0, DuplicateMasks=0, Served=0;
        uint64_t FairEdges=0, Resumes=0;
        uint64_t ReserveEnqueues=0, PeakReady=0, PeakReserve=0, MaxWaitPops=0;
    };
    class FCascade
    {
        std::vector<std::vector<int32_t>> Edges;
        std::vector<uint8_t> Pending,Seen;
        std::vector<int32_t> Ready,Overflow;
        std::vector<uint64_t> EnqueuedAt;
        FCascadeStats Totals;
        size_t Capacity;
        uint64_t Epoch;
        // Optional IMP2-style FIFO. Intrusive links allocate exactly one slot
        // per vertex. A high-degree vertex yields after a bounded edge slice.
        bool Fair=false;
        std::vector<int32_t> Next;
        std::vector<size_t> Cursor;
        std::vector<uint8_t> Active;
        int32_t First=-1,Last=-1;
        size_t Queued=0;
        void QueueFair(int32_t I)
        {
            if(Last>=0) Next[Last]=I;
            else First=I;
            Last=I;
            Next[I]=-1;
            EnqueuedAt[I]=Totals.Served;
            ++Queued;
            if(Queued>Capacity) ++Totals.ReserveEnqueues;
            Totals.PeakReady=std::max<uint64_t>(Totals.PeakReady,std::min(Capacity,Queued));
            Totals.PeakReserve=std::max<uint64_t>(Totals.PeakReserve,Queued-std::min(Capacity,Queued));
        }
        void ServeFair()
        {
            const auto I=First;
            First=Next[I];
            if(--Queued==0) Last=-1;
            Totals.MaxWaitPops=std::max(Totals.MaxWaitPops,Totals.Served-EnqueuedAt[I]);
            ++Totals.Served;
            if(!Active[I])
            {
                Active[I]=Pending[I];
                Pending[I]=0;
                Seen[I]|=Active[I];
                Cursor[I]=0;
            }
            const auto& Out=Edges[I];
            const size_t Stop=Cursor[I]+std::min(Capacity,Out.size()-Cursor[I]);
            while(Cursor[I]<Stop)
            {
                Request(Out[Cursor[I]++],Active[I],Epoch);
                ++Totals.FairEdges;
            }
            if(Cursor[I]==Out.size()) Active[I]=0;
            else ++Totals.Resumes;
            if(Active[I] || Pending[I]) QueueFair(I);
        }
    public:
        explicit FCascade(size_t Cap,uint64_t Generation,bool UseFair=false):
            Capacity(std::max(size_t(1),Cap)),Epoch(Generation),Fair(UseFair){}
        void Resize(size_t N)
        {
            // A resized graph starts a new event. Never replay a stale slot.
            First=Last=-1;
            Queued=0;
            if(Fair)
            {
                Next.assign(N,-1);
                Cursor.assign(N,0);
                Active.assign(N,0);
            }
            Ready.clear();
            Overflow.clear();
            Totals={};
            Edges.clear();
            Edges.resize(N);
            Pending.assign(N,0);
            Seen.assign(N,0);
            EnqueuedAt.resize(N);
        }
        bool Connect(int32_t From,int32_t To)
        {
            if(size_t(From)>=Edges.size() || size_t(To)>=Edges.size()) return false;
            Edges[From].push_back(To);
            return true;
        }
        bool Request(int32_t Id,uint8_t Mask,uint64_t Generation)
        {
            if(Generation!=Epoch || size_t(Id)>=Pending.size() || !Mask) return false;
            const auto Added=uint8_t(Mask & ~(Seen[Id]|Pending[Id]));
            ++Totals.Requests;
            if(!Added) { ++Totals.DuplicateMasks; return true; }
            if(Fair)
            {
                if(!Pending[Id] && !Active[Id])
                {
                    if(!Seen[Id]) ++Totals.Unique;
                    QueueFair(Id);
                }
                Pending[Id]|=Added;
                return true;
            }
            if(!Pending[Id])
            {
                if(!Seen[Id]) ++Totals.Unique;
                // At most one outstanding slot per vertex across both queues.
                EnqueuedAt[Id]=Totals.Served;
                if(Ready.size()<Capacity) Ready.push_back(Id);
                else { Overflow.push_back(Id); ++Totals.ReserveEnqueues; }
                Totals.PeakReady=std::max<uint64_t>(Totals.PeakReady,Ready.size());
                Totals.PeakReserve=std::max<uint64_t>(Totals.PeakReserve,Overflow.size());
            }
            Pending[Id]|=Added;
            return true;
        }
        size_t Backlog() const { return Fair?Queued:Ready.size()+Overflow.size(); }
        void Drain(size_t Budget)
        {
            while(Budget && Backlog())
            {
                if(Fair) { ServeFair(); --Budget; continue; }
                if(Ready.empty())
                {
                    const size_t N=std::min(Capacity,Overflow.size());
                    Ready.assign(Overflow.end()-N,Overflow.end());
                    Overflow.resize(Overflow.size()-N);
                }
                const auto I=Ready.back();
                Ready.pop_back();
                Totals.MaxWaitPops=std::max(Totals.MaxWaitPops,Totals.Served-EnqueuedAt[I]);
                ++Totals.Served;
                const auto Bits=Pending[I];
                Pending[I]=0;
                Seen[I]|=Bits;
                for(auto J:Edges[I]) Request(J,Bits,Epoch);
                --Budget;
            }
        }
        const FCascadeStats& Stats() const { return Totals; }
        uint8_t Mask(int32_t Id) const { return size_t(Id)<Seen.size()?Seen[Id]:0; }
    };
}
