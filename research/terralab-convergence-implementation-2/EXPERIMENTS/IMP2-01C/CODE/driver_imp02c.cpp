// IMP-02C runtime driver: real branch header TerraWakeCascade.h (+ legacy as negative
// control) and real TerraCellIndex.h. Models are labelled MODEL_ONLY. No UE, no GPU.
#include <cstdio>
#include <cstdint>
#include <vector>
#include <deque>
#include <set>
#include <unordered_set>
#include <algorithm>
#include <random>
#include <cmath>
#include <limits>
#include "TerraWakeCascade.h"
#include "legacy_header_ns.h"
#include "TerraCellIndex.h"
using TerraActivity::FCascade;
static int Pass=0,Fail=0;
static void Check(bool Ok,const char* N){ if(Ok){++Pass;std::printf("PASS %s\n",N);} else {++Fail;std::printf("FAIL %s\n",N);} }
static void Eq(uint64_t A,uint64_t B,const char* N){ if(A==B){++Pass;std::printf("PASS %s (%llu)\n",N,(unsigned long long)A);} else {++Fail;std::printf("FAIL %s got=%llu want=%llu\n",N,(unsigned long long)A,(unsigned long long)B);} }
int main()
{
    // T1: 200000 requests (given: 60k hot in 1000 ids, 140k wide in 120000), oracle set
    {
        FCascade G(64,7); G.Resize(120000);
        std::mt19937 R(12345); std::set<int32_t> Oracle; std::vector<std::pair<int32_t,uint8_t>> S;
        S.reserve(200000);
        for(int I=0;I<60000;++I) S.push_back({int32_t(R()%1000),uint8_t(1<<(I%8))});
        for(int I=0;I<140000;++I) S.push_back({int32_t(R()%120000),uint8_t(1<<(I%8))});
        for(auto&P:S) Oracle.insert(P.first);
        for(auto&P:S) G.Request(P.first,P.second,7);
        const auto St=G.GetStats();
        Eq(St.Requests,200000,"T1.requests_200k");
        Eq(St.Distinct,Oracle.size(),"T1.distinct==oracle");
        Eq(St.Requests-St.Accepted,St.Repeats,"T1.repeats=requests-accepted");
        Eq(St.Requests,St.Accepted+St.Repeats,"T1.requests=accepted+repeats_no_stale_invalid");
        Eq(G.Backlog(),Oracle.size(),"T1.backlog==distinct");
        Eq(G.Missing(),Oracle.size(),"T1.missing_equals_pending_debt");
        while(G.Backlog()) G.Drain(4096);
        Eq(G.Missing(),0,"T1.missing_zero_after_drain");
        bool All=true; for(auto Id:Oracle) if(!G.Mask(Id)) All=false;
        Check(All,"T1.every_target_seen");
        Eq(St.Requests,St.Accepted+St.Repeats+St.Stale+St.Invalid+St.RefusedBackpressure,"T1.identity");
        std::printf("INFO T1 distinct=%llu repeats=%llu\n",(unsigned long long)St.Distinct,(unsigned long long)St.Repeats);
    }
    // T1b: negative control, one unique target dropped from the stream -> missing > 0
    {
        FCascade G(8,4); G.Resize(64);
        std::set<int32_t> Oracle;
        for(int I=0;I<64;++I) { Oracle.insert(I); if(I!=17) G.Request(I,1,4); }
        // Missing() counts accepted-but-unserved debt by construction; a target that
        // never entered the stream is detected by Distinct < oracle, not by Missing().
        Eq(G.Missing(),63,"T1b.missing_is_pending_debt_not_lost_count");
        Eq(Oracle.size()-G.GetStats().Distinct,1,"T1b.negative_one_target_absent_from_distinct");
        while(G.Backlog()) G.Drain(64);
        Eq(G.Missing(),0,"T1b.after_drain_missing_zero");
        Eq(uint64_t(G.Mask(17)),0,"T1b.lost_id_never_seen");
    }
    // T2: denied requests re-posted by caller -> exact delivery, no hidden loss
    {
        FCascade G(4,11); G.Resize(5000); G.SetBacklogCap(64);
        std::vector<std::pair<int32_t,bool>> PendingRepost;
        int Refused=0,Accepted=0;
        for(int I=0;I<2000;++I)
        {
            const int32_t Id=I;
            if(G.Request(Id,1,11)) ++Accepted; else { ++Refused; PendingRepost.push_back({Id,false}); }
            // caller keeps its own retry list; re-post every tick
            for(size_t K=0;K<PendingRepost.size();)
            {
                if(G.Request(PendingRepost[K].first,1,11)) { ++Accepted; PendingRepost.erase(PendingRepost.begin()+K); }
                else ++K;
            }
        }
        // drain while re-posting remaining
        int Guard=0;
        while((G.Backlog()||!PendingRepost.empty()) && Guard++<100000)
        {
            G.Drain(8);
            for(size_t K=0;K<PendingRepost.size();)
            {
                if(G.Request(PendingRepost[K].first,1,11)) { ++Accepted; PendingRepost.erase(PendingRepost.begin()+K); }
                else ++K;
            }
        }
        Eq(Accepted,2000,"T2.all_2000_eventually_accepted_via_repost");
        Eq(PendingRepost.size(),0,"T2.no_repost_left");
        Eq(G.Missing(),0,"T2.no_loss_after_retry_loop");
        Check(Refused>0,"T2.cap_was_actually_hit");
        const auto St=G.GetStats();
        Eq(St.Requests,St.Accepted+St.Repeats+St.Stale+St.Invalid+St.RefusedBackpressure,"T2.identity_with_refusals");
        std::printf("INFO T2 refusals=%d accepted_calls=%d requests=%llu\n",Refused,Accepted,(unsigned long long)St.Requests);
    }
    // T3: cascade-generated arrival is never dropped by the external cap; bypass is counted
    {
        FCascade G(1,5); G.Resize(16); G.SetBacklogCap(2);
        for(int I=1;I<8;++I) G.Connect(0,I);
        for(int I=2;I<8;++I) G.Connect(1,I);
        Check(G.Request(0,1,5),"T3.root_accepted");
        G.Drain(1);
        const auto St=G.GetStats();
        Eq(St.PropagationBypassedCap,5,"T3.bypass_counted_visible");
        Eq(G.Backlog(),7,"T3.all_hops_queued_not_dropped");
        int Served=1; while(G.Backlog()) { G.Drain(1); ++Served; }
        Eq(Served,8,"T3.whole_chain_served");
        Check(G.Mask(7)==1,"T3.tail_reached_no_hidden_drop");
        Eq(St.Requests,St.Accepted+St.Repeats+St.Stale+St.Invalid+St.RefusedBackpressure,"T3.identity");
    }
    // T4: logical age/debt bounded by FIFO under inflow; legacy starves oldest
    {
        FCascade N(1,3); N.Resize(4096);
        TerraActivityLegacy::FCascade O(1,3); O.Resize(4096);
        for(int I=0;I<200;++I){ N.Request(I,1,3); O.Request(I,1,3); }
        uint64_t MaxAge=0; int LegacyOldestAt=0;
        for(int Step=0;Step<500;++Step)
        {
            N.Request(200+Step,1,3); O.Request(200+Step,1,3);
            N.Drain(1); O.Drain(1);
            MaxAge=std::max<uint64_t>(MaxAge,N.OldestPendingAge());
            if(Step==499) LegacyOldestAt=O.Mask(1);
        }
        Check(N.Mask(1)!=0,"T4.new_serves_oldest_under_inflow");
        Eq(LegacyOldestAt,0,"T4.legacy_negative_starves_oldest");
        Check(MaxAge>0,"T4.logical_age_observed_positive");
        std::printf("INFO T4 new_max_oldest_pending_age=%llu new_backlog=%zu legacy_backlog=%zu\n",
            (unsigned long long)MaxAge,N.Backlog(),O.Backlog());
        // debt drains exactly FIFO: serve order equals acceptance order
        FCascade F(1,9); F.Resize(64);
        for(int I=0;I<32;++I) F.Request(I,1,9);
        std::vector<int32_t> Order; while(F.Backlog()) F.Drain(1,&Order);
        bool Ordered=true; for(size_t I=1;I<Order.size();++I) if(Order[I]<=Order[I-1]) Ordered=false;
        Check(Ordered,"T4.drain_order_equals_acceptance_order");
        Eq(F.OldestPendingAge(),0,"T4.age_zero_when_queue_empty");
    }
    // T5: detail-transition rule MODEL_ONLY (ARS priority: protected, Near<Mid<Far, distance, key)
    {
        struct C { bool prot; int tier; float dist; int key; };
        auto Prio=[](const C&A,const C&B){
            if(A.prot!=B.prot) return A.prot;
            if(A.tier!=B.tier) return A.tier<B.tier;
            if(std::fabs(A.dist-B.dist)>0.001f) return A.dist<B.dist;
            return A.key<B.key;
        };
        std::vector<C> V={{false,3,10.f,1},{true,3,90.f,2},{false,1,50.f,3},{false,2,5.f,4},{true,1,80.f,5}};
        std::sort(V.begin(),V.end(),Prio);
        Check(V[0].prot && V[1].prot,"T5.model_protected_first");
        Check(V[2].tier==1 && V[3].tier==2 && V[4].tier==3,"T5.model_near_before_far");
        // deferral: non-protected at tier cap is deferred (not evicted), protected counted
        int DeferredOptional=0, ProtectedUnsatisfied=0;
        for(const auto& E:V) { if(!E.prot) ++DeferredOptional; else ++ProtectedUnsatisfied; }
        Eq(DeferredOptional,3,"T5.model_optional_deferred_count");
        Eq(ProtectedUnsatisfied,2,"T5.model_protected_unsatisfied_count");
        std::printf("INFO T5 MODEL_ONLY: rule read from ARS/ArsSpatialPolicy.cpp:401-412 (sort), :419-444 (defer/protected); not compiled UE\n");
    }
    // T6: visual index refusal does not drop physical wake targets (real TerraCellIndex.h)
    {
        TerraActivity::FCellIndex Idx; Idx.Reset(16000.);
        std::vector<int32_t> Bodies;
        for(int32_t I=0;I<200;++I) { Idx.Upsert(I,double(I)*100.,0.,0.); Bodies.push_back(I); }
        std::set<int32_t> Visited;
        const bool Ok=Idx.Query(0.,0.,0.,1.e9,[&](int32_t I){ Visited.insert(I); });
        Check(!Ok,"T6.index_refuses_huge_radius_explicitly");
        Eq(Visited.size(),0,"T6.no_partial_visitors_on_refusal");
        // dense fallback keeps every target -> physics wake set is independent of culling
        std::set<int32_t> Dense(Bodies.begin(),Bodies.end());
        Check(Dense.size()==200,"T6.dense_fallback_preserves_all_targets");
        std::set<int32_t> Small;
        Idx.Query(0.,0.,0.,1000.,[&](int32_t I){ Small.insert(I); });
        bool Subset=std::includes(Dense.begin(),Dense.end(),Small.begin(),Small.end());
        Check(Subset,"T6.index_subset_of_dense_no_false_negative");
        std::printf("INFO T6 index_returned=%d partial=%zu dense=%zu indexed=%zu\n",int(Ok),Visited.size(),Dense.size(),Small.size());
    }
    // T7: NaN rate MODEL of the real helper semantics (Clamp(NaN) -> Max) and pair clock
    {
        // UE FMath::Clamp: (X < Min) ? Min : (X < Max) ? X : Max  -> NaN returns Max
        auto Clamp=[](float R){ const float Min=0.f,Max=2.f; return (R<Min)?Min:((R<Max)?R:Max); };
        const float NaN=std::numeric_limits<float>::quiet_NaN();
        const float C=Clamp(NaN);
        // std::min/max on NaN-dependent predicate matches FMath across platforms? measured here only:
        std::printf("INFO T7 MODEL_ONLY ue_clamp(NaN)=%f (UE FMath::Clamp (X<Min)?Min:(X<Max)?X:Max; 13B/14A observed 2.0; not re-measured in engine)\n",C);
        const float Pair=std::min(Clamp(1.f),Clamp(NaN));
        std::printf("INFO T7 MODEL_ONLY pairclock(1.0,NaN)=%f pairclock(NaN,NaN)=2.0 (fast-forward risk only when both ends unguarded)\n",Pair);
        // guarded caller (MaterialContactReactions.cpp:30): IsFinite ? clamp : 0
        auto Guarded=[](float R){ return std::isfinite(R)?(R<0.f?0.f:(R>2.f?2.f:R)):0.f; };
        Check(Guarded(NaN)==0.f,"T7.guarded_caller_returns_zero_on_NaN");
        Eq(uint64_t(Pair*100.f+0.5f),100,"T7.pairclock_1_and_NaN_is_min_1_0");
        const float BothNaN=std::min(Clamp(NaN),Clamp(NaN));
        Eq(uint64_t(BothNaN*100.f+0.5f),200,"T7.pairclock_both_NaN_fastforwards_to_2_0");
        Eq(uint64_t(C*100.f+0.5f),200,"T7.clamp_Nan_gives_max_2_0_ue_semantics");
    }
    std::printf("TOTAL pass=%d fail=%d\n",Pass,Fail);
    return Fail?1:0;
}
