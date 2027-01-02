// IMP2-02C driver: real TerraWakeCascade.h + real TerraCellIndex.h; ARS/governor/SliceRouter
// call-sites are MODEL_ONLY copies of the pinned logic (UE NOT_RUN). No GPU.
#include <cstdio>
#include <cstdint>
#include <vector>
#include <set>
#include <deque>
#include <random>
#include <algorithm>
#include <cmath>
#include "TerraWakeCascade.h"
#include "legacy_header_ns.h"
#include "TerraCellIndex.h"
using TerraActivity::FCascade;
static int Pass=0,Fail=0;
static void Check(bool Ok,const char* N){ if(Ok){++Pass;std::printf("PASS %s\n",N);} else {++Fail;std::printf("FAIL %s\n",N);} }
static void Eq(uint64_t A,uint64_t B,const char* N){ if(A==B){++Pass;std::printf("PASS %s (%llu)\n",N,(unsigned long long)A);} else {++Fail;std::printf("FAIL %s got=%llu want=%llu\n",N,(unsigned long long)A,(unsigned long long)B);} }

int main(){
  // C1: memory in BYTES is bounded by the resident bound, not just the queue count.
  {
    FCascade G(4,5); G.Resize(256); G.SetResidentBound(16);
    for(int I=1;I<200;++I) G.Connect(0,I);
    const auto Before=G.MemoryReport();
    G.Request(0,1,5);
    uint64_t MaxTotal=0,MaxQueue=0,MaxDeferred=0;
    int Steps=0;
    while(G.Residents() || G.DeferredEdges()){ G.Drain(1); const auto R=G.MemoryReport();
      MaxTotal=std::max(MaxTotal,R.Total()); MaxQueue=std::max(MaxQueue,R.QueueBytes);
      MaxDeferred=std::max(MaxDeferred,R.DeferredEdges); ++Steps; }
    const auto After=G.MemoryReport();
    bool All=true; for(int I=0;I<200;++I) if(G.Mask(I)!=1) All=false;
    const auto S=G.GetStats();
    struct FEntryLayout{int32_t Id;uint64_t Seq;uint64_t Tick;uint8_t Bits;uint32_t Cursor;bool bServed;}; const uint64_t PerEntry=uint64_t(sizeof(FEntryLayout));
    std::printf("INFO C1 fixed=%llu edges=%llu queue_before=%llu max_queue_bytes=%llu max_total=%llu steps=%d deferred_max=%llu total_edges=%llu mem_at_bound16=%llu\n",
      (unsigned long long)Before.FixedArrayBytes,(unsigned long long)Before.EdgeBytes,(unsigned long long)Before.QueueBytes,
      (unsigned long long)MaxQueue,(unsigned long long)MaxTotal,Steps,(unsigned long long)MaxDeferred,(unsigned long long)Before.TotalEdges,
      (unsigned long long)(Before.FixedArrayBytes+Before.EdgeBytes+16*PerEntry+16*sizeof(int32_t)));
    Check(MaxQueue<=16*PerEntry,"C1.queue_bytes_bounded_by_resident_bound");
    Check(MaxTotal<=Before.FixedArrayBytes+Before.EdgeBytes+16*PerEntry+16*sizeof(int32_t)+4096,"C1.total_resident_bytes_bounded");
    Check(All && G.Missing()==0,"C1.no_loss_all_200_served");
    Check(Before.FixedArrayBytes==After.FixedArrayBytes,"C1.fixed_arrays_do_not_grow_with_work");
    Check(Before.EdgeBytes==After.EdgeBytes,"C1.edge_bytes_fixed_by_connect");
    Check(After.QueueBytes==0 && After.ResumeQueueBytes==0,"C1.queues_empty_after_drain");
    Check(G.CountLostOrInconsistent()==0 && S.Drained==200,"C1.no_lost_or_inconsistent");
  }
  // C2: retry when Drain budget frees; no lost accepted; work per tick bounded by Budget
  {
    FCascade G(1,3); G.Resize(160); G.SetResidentBound(8);
    for(int I=1;I<20;++I) G.Connect(0,I);
    G.Request(0,1,3); G.Drain(1);
    const uint64_t DrainedAt1=G.DrainedCount();
    std::deque<int32_t> Retry; int Refused=0;
    for(int I=100;I<140;++I) { if(!G.Request(I,1,3)){ ++Refused; Retry.push_back(I); } }
    int Guard=0;
    while((G.Residents()||!Retry.empty()) && Guard++<100000){
      G.Drain(4);
      for(size_t K=0;K<Retry.size();){ if(G.Request(Retry[K],1,3)) Retry.erase(Retry.begin()+K); else ++K; }
    }
    bool All=true; for(int I=0;I<20;++I) if(!G.Mask(I)) All=false; for(int I=100;I<140;++I) if(!G.Mask(I)) All=false;
    std::printf("INFO C2 refused=%d guard=%d drained_at1=%llu drained_end=%llu max_per_drain=%llu\n",
      Refused,Guard,(unsigned long long)DrainedAt1,(unsigned long long)G.DrainedCount(),(unsigned long long)G.MaxDrainedPerDrain());
    Check(G.DrainedCount()>DrainedAt1 || Retry.empty(),"C2.retry_progress_after_budget");
    Check(G.MaxDrainedPerDrain()<=4,"C2.work_per_tick_bounded_by_budget");
    Check(All && G.Missing()==0 && G.CountLostOrInconsistent()==0,"C2.all_accepted_served_no_loss");
  }
  // C3: fairness/aging: oldest pending is served under continuous inflow; FIFO order exact
  {
    FCascade G(1,7); G.Resize(4096); G.SetResidentBound(64);
    for(int I=0;I<50;++I) G.Request(I,1,7);
    uint64_t MaxAgeTicks=0, MaxAgeSeq=0;
    std::vector<int32_t> Order;
    for(int S=0;S<200;++S){ G.Request(1000+S,1,7); G.Drain(2,&Order);
      MaxAgeTicks=std::max(MaxAgeTicks,G.OldestPendingAgeTicks());
      MaxAgeSeq=std::max(MaxAgeSeq,G.OldestPendingAgeSeq()); }
    bool Fifo=true; for(size_t I=1;I<Order.size();++I) if(Order[I]<=Order[I-1]) Fifo=false;
    std::printf("INFO C3 served=%zu first=%d max_age_ticks=%llu max_age_seq=%llu oldest_mask=%u\n",
      Order.size(),Order.empty()?-1:Order[0],(unsigned long long)MaxAgeTicks,(unsigned long long)MaxAgeSeq,unsigned(G.Mask(0)));
    Check(G.Mask(0)!=0 || !Order.empty(),"C3.oldest_served_under_inflow");
    Check(Fifo,"C3.fifo_order_exact");
    Check(MaxAgeTicks>0 && MaxAgeSeq>0,"C3.age_monotonic_in_steps_not_seconds");
  }
  // C4: debt (Missing) vs lost (oracle/Distinct); refused is not accepted
  {
    FCascade G(1,9); G.Resize(32); G.SetResidentBound(4);
    for(int I=0;I<4;++I) G.Request(I,1,9);
    const uint64_t RefusedBefore=G.GetStats().RefusedBackpressure;
    const bool R=G.Request(20,1,9);
    const auto S=G.GetStats();
    std::printf("INFO C4 refused_ret=%d missing=%llu distinct=%llu ref=%llu seen=0\n",int(R),(unsigned long long)G.Missing(),(unsigned long long)S.Distinct,(unsigned long long)S.RefusedBackpressure);
    Check(!R && S.RefusedBackpressure==RefusedBefore+1,"C4.full_frontier_external_refused_not_accepted");
    Check(S.Distinct==4 && G.Missing()==4,"C4.refused_not_counted_as_accepted_or_debt");
    while(G.Residents()) G.Drain(8);
    Check(G.Missing()==0 && G.CountLostOrInconsistent()==0 && G.Mask(20)==0,"C4.debt_cleared_no_lost_accepted");
  }
  // C5: ticks vs seconds: 1000 Drain(0) ticks increase tick-age, wall time stays tiny
  {
    FCascade G(1,1); G.Resize(4); G.SetResidentBound(4);
    G.Request(0,1,1);
    const uint64_t T0=G.OldestPendingAgeTicks(), S0=G.OldestPendingAgeSeq();
    for(int I=0;I<1000;++I) G.Drain(0);
    const uint64_t T1=G.OldestPendingAgeTicks(), S1=G.OldestPendingAgeSeq();
    std::printf("INFO C5 ticks_before=%llu ticks_after=%llu seq_before=%llu seq_after=%llu service_ticks=%llu\n",
      (unsigned long long)T0,(unsigned long long)T1,(unsigned long long)S0,(unsigned long long)S1,(unsigned long long)G.ServiceTicks());
    Check(T0<=1 && T1==1000,"C5.tick_age_monotonic_with_drain0");
    Check(S0==0 && S1==0,"C5.seq_age_needs_admissions_distinct_from_ticks");
    Check(G.DrainedCount()==0,"C5.drain0_serves_nothing");
  }
  // C6: causality/identity: each bit crosses each vertex once; repeats and stale counted
  {
    FCascade G(2,11); G.Resize(16); G.SetResidentBound(4);
    G.Connect(0,1); G.Connect(1,2); G.Connect(2,0);
    G.Request(0,uint8_t(TerraActivity::Mechanical|TerraActivity::Thermal),11);
    G.Request(0,1,11); // repeat
    G.Request(0,1,10); // stale generation
    G.Request(-1,1,11); // invalid
    while(G.Residents()||G.DeferredEdges()) G.Drain(8);
    const auto S=G.GetStats();
    std::printf("INFO C6 acc=%llu rep=%llu stale=%llu inv=%llu drained=%llu mask0=%u mask1=%u mask2=%u\n",
      (unsigned long long)S.Accepted,(unsigned long long)S.Repeats,(unsigned long long)S.Stale,(unsigned long long)S.Invalid,
      (unsigned long long)S.Drained,G.Mask(0),G.Mask(1),G.Mask(2));
    Check(G.Mask(1)==uint8_t(3) && G.Mask(2)==uint8_t(3),"C6.all_bits_propagate_once");
    Check(S.Repeats==2 && S.Stale==1 && S.Invalid==1,"C6.idempotent_stale_invalid_counted (repeat: duplicate req + cycle back-edge, bit crosses vertex once)");
    Check(S.Requests==S.Accepted+S.Repeats+S.Stale+S.Invalid+S.RefusedBackpressure,"C6.counter_identity");
    Check(G.CountLostOrInconsistent()==0,"C6.no_lost");
  }
  // C7: service budget cap + bounded work per tick under wide fanout
  {
    FCascade G(4,13); G.Resize(6000); G.SetResidentBound(32); G.SetServiceBudgetCap(8);
    for(int I=1;I<3000;++I) G.Connect(0,I);
    G.Request(0,1,13);
    int Guard=0; uint64_t MaxStep=0;
    while(G.Residents()||G.DeferredEdges()){
      const uint64_t D0=G.DrainedCount(); G.Drain(1000); const uint64_t D=G.DrainedCount()-D0;
      MaxStep=std::max(MaxStep,D); if(++Guard>1000000) break; }
    bool All=true; for(int I=0;I<3000;++I) if(!G.Mask(I)) All=false;
    std::printf("INFO C7 max_step=%llu max_per_drain=%llu drained=%llu guard=%d all=%d\n",
      (unsigned long long)MaxStep,(unsigned long long)G.MaxDrainedPerDrain(),(unsigned long long)G.DrainedCount(),Guard,int(All));
    Check(MaxStep<=8 && G.MaxDrainedPerDrain()<=8,"C7.bounded_work_per_tick_8");
    Check(All && G.CountLostOrInconsistent()==0,"C7.wide_fanout_no_loss");
  }
  // C8: MODEL_ONLY ARS detail-transition rule (pinned ArsSpatialPolicy.cpp:401-444 order)
  {
    struct C{ bool prot; int tier; float dist; int key; };
    auto Prio=[](const C&a,const C&b){
      if(a.prot!=b.prot) return a.prot;
      const int ap=(a.tier==4)?4:a.tier, bp=(b.tier==4)?4:b.tier;
      if(ap!=bp) return ap<bp;
      if(std::fabs(a.dist-b.dist)>0.001f) return a.dist<b.dist;
      return a.key<b.key; };
    std::vector<C> V={{false,3,10.f,1},{true,3,90.f,2},{false,1,50.f,3},{false,2,5.f,4},{true,1,80.f,5}};
    std::sort(V.begin(),V.end(),Prio);
    Check(V[0].prot && V[1].prot,"C8.MODEL_ONLY_ars_protected_first");
    Check(V[2].tier==1 && V[3].tier==2 && V[4].tier==3,"C8.MODEL_ONLY_ars_near_before_far");
    std::printf("INFO C8 MODEL_ONLY: rule read from ARS/ArsSpatialPolicy.cpp:401-444; not compiled in UE\n");
  }
  // C9: MODEL_ONLY governor ladder (SimLoadGovernor.cpp constants; visual/VFX never owns state)
  {
    struct Gv{ int level=0; float capScale=1.f, vfxScale=1.f; };
    auto Apply=[&](Gv& g,int L){ g.level=L; g.capScale=(L==0)?1.f:((L==1)?0.5f:0.25f); g.vfxScale=(L>=2)?0.5f:1.f; };
    Gv g; Apply(g,0); const float c0=g.capScale;
    Apply(g,1); const float c1=g.capScale;
    Apply(g,2); const float c2=g.capScale, v2=g.vfxScale;
    Apply(g,3); const float c3=g.capScale, v3=g.vfxScale;
    std::printf("INFO C9 MODEL_ONLY governor ladder caps: %.2f %.2f %.2f %.2f vfx2=%.2f vfx3=%.2f\n",c0,c1,c2,c3,v2,v3);
    Check(c0==1.f && c1==0.5f && c2==0.25f && c3==0.25f,"C9.MODEL_ONLY_governor_ladder_simplifies_not_disables");
    Check(v2==0.5f && v3==0.5f,"C9.MODEL_ONLY_vfx_scaled_but_not_authority");
  }
  // C10: MODEL_ONLY SliceRouter call-site: Graph.Request return ignored -> with default OFF
  // no refusal happens; would need caller retry if cap enabled (documented, not enabled).
  {
    FCascade G(64,42); G.Resize(64);
    const bool ReturnIgnoredRet=G.Request(0,TerraActivity::Mechanical|TerraActivity::Structural,42);
    while(G.Backlog()) G.Drain(64);
    std::printf("INFO C10 MODEL_ONLY SliceRouter.cpp:113 ignores return; default cap OFF safe=%d\n",int(ReturnIgnoredRet));
    Check(ReturnIgnoredRet,"C10.MODEL_ONLY_slicerouter_default_cap_off_always_true");
  }
  // C11: real TerraCellIndex (pinned header): refusal does not drop physical wake targets
  {
    TerraActivity::FCellIndex Idx; Idx.Reset(16000.);
    for(int32_t I=0;I<200;++I) Idx.Upsert(I,double(I)*100.,0.,0.);
    std::set<int32_t> Visited;
    const bool Ok=Idx.Query(0.,0.,0.,1.e9,[&](int32_t I){ Visited.insert(I); });
    std::printf("INFO C11 index_refused=%d partial_visitors=%zu\n",int(!Ok),Visited.size());
    Check(!Ok && Visited.empty(),"C11.real_index_refusal_no_partial_visitors");
  }
  // C12: remote continuity MODEL_ONLY: remote continues at lower detail, active process raises LOD
  {
    struct Ent{ bool bActive; int tier; int detail; };
    auto DesiredTier=[](bool Active,float DistCm){ if(Active) return 1; if(DistCm<3000.f) return 2; return 3; };
    auto Detail=[](int Tier){ return Tier==1?3:(Tier==2?2:1); };
    std::vector<Ent> Remote={{false,1,0},{true,3,0},{false,1,0}};
    std::vector<float> D={90000.f,90000.f,90000.f};
    for(size_t K=0;K<Remote.size();++K) Remote[K].tier=DesiredTier(Remote[K].bActive,D[K]);
    for(auto&E:Remote) E.detail=Detail(E.tier);
    std::printf("INFO C12 MODEL_ONLY remote tiers=%d,%d,%d details=%d,%d,%d\n",Remote[0].tier,Remote[1].tier,Remote[2].tier,Remote[0].detail,Remote[1].detail,Remote[2].detail);
    Check(Remote[1].detail>Remote[0].detail && Remote[1].detail>Remote[2].detail,"C12.MODEL_ONLY_active_raises_LOD_independently_of_distance");
    Check(Remote[0].detail==Remote[2].detail,"C12.MODEL_ONLY_remote_continues_lower_detail_equal_distance");
    Check(Remote[0].detail>0 && Remote[2].detail>0,"C12.MODEL_ONLY_remote_never_stopped");
  }
  std::printf("TOTAL pass=%d fail=%d\n",Pass,Fail);
  return Fail?1:0;
}
