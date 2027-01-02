// IMP2-01C: real resident bound (bounded frontier + resumable cursor). No UE, no GPU.
#include "TerraWakeCascade.h"
#include <cstdio>
#include <cstdint>
#include <vector>
#include <set>
#include <deque>
#include <random>
#include <chrono>
using TerraActivity::FCascade;
static int Pass=0,Fail=0;
static void Check(bool Ok,const char* N){ if(Ok){++Pass;std::printf("PASS %s\n",N);} else {++Fail;std::printf("FAIL %s\n",N);} }
int main(){
  // B1: fanout 200, external cap 4, resident bound 16 -> backlog never exceeds 16, all 200 served
  {
    FCascade G(1,5); G.Resize(256); G.SetExternalAdmissionCap(4); G.SetResidentBound(16);
    for(int I=1;I<200;++I) G.Connect(0,I);
    Check(G.Request(0,1,5),"B1.root_accepted");
    size_t MaxSeen=0; int Steps=0;
    while(G.Residents()){ G.Drain(1); if(G.Residents()>MaxSeen) MaxSeen=G.Residents(); ++Steps; }
    const auto S=G.GetStats();
    bool All=true; for(int I=0;I<200;++I) if(G.Mask(I)!=1) All=false;
    std::printf("INFO B1 residents_max=%zu stats_max_residents=%llu backlog=%zu deferred=%llu steps=%d accepted=%llu bypass=%llu drained=%llu\n",
      MaxSeen,(unsigned long long)S.MaxResidents,G.Backlog(),(unsigned long long)G.DeferredEdges(),Steps,
      (unsigned long long)S.Accepted,(unsigned long long)S.PropagationBypassedCap,(unsigned long long)S.Drained);
    Check(MaxSeen<=16 && S.MaxResidents<=16,"B1.resident_bound_enforced_16");
    Check(G.Backlog()<=16,"B1.backlog_never_past_bound");
    Check(All,"B1.all_200_targets_served_no_loss");
    Check(G.Missing()==0 && G.DeferredEdges()==0,"B1.no_debt_no_deferred_after_drain");
    Check(S.Drained==200,"B1.each_vertex_served_once");
    Check(S.PropagationBypassedCap==0,"B1.no_legacy_bypass_in_bounded_mode");
    Check(S.Requests==S.Accepted+S.Repeats+S.Stale+S.Invalid+S.RefusedBackpressure,"B1.identity");
  }
  // B2: external request refused when frontier is full; nothing lost, retry works
  {
    FCascade G(1,7); G.Resize(64); G.SetResidentBound(8);
    for(int I=0;I<8;++I) Check(G.Request(I,1,7),"B2.fill");
    const bool Ref=!G.Request(50,1,7);
    const auto S=G.GetStats();
    std::printf("INFO B2 refused_full=%d RefusedBackpressure=%llu backlog=%zu\n",int(Ref),(unsigned long long)S.RefusedBackpressure,G.Backlog());
    Check(Ref && S.RefusedBackpressure==1,"B2.external_backpressure_explicit");
    Check(G.Missing()==8 && G.Backlog()==8,"B2.accepted_targets_intact");
    G.Drain(1);
    Check(G.Request(50,1,7),"B2.retry_after_slot_freed");
    while(G.Residents()) G.Drain(1);
    bool All=true; for(int I=0;I<8;++I) if(!G.Mask(I)) All=false;
    Check(All && G.Mask(50),"B2.no_lost_target");
  }
  // B3: cycle 0->1->2->0 (and self-loop), terminates, each bit once
  {
    FCascade G(4,9); G.Resize(8); G.SetResidentBound(4);
    G.Connect(0,1); G.Connect(1,2); G.Connect(2,0); G.Connect(1,1); G.Connect(2,3);
    G.Request(0,1,9);
    int Guard=0; while(G.Residents() && Guard++<1000) G.Drain(1);
    const auto S=G.GetStats();
    std::printf("INFO B3 drained=%llu guard=%d m0=%u m1=%u m2=%u m3=%u\n",(unsigned long long)S.Drained,Guard,
      G.Mask(0),G.Mask(1),G.Mask(2),G.Mask(3));
    Check(S.Drained==4 && Guard<1000,"B3.cycle_terminates");
    Check(G.Mask(0)==1&&G.Mask(1)==1&&G.Mask(2)==1&&G.Mask(3)==1,"B3.bits_propagated_once");
    Check(S.Repeats>0,"B3.repeats_counted_on_cycle");
  }
  // B4: deep chain 5000, bound 8 -> resident <=8, all served
  {
    FCascade G(2,3); G.Resize(5000); G.SetResidentBound(8);
    for(int I=0;I+1<5000;++I) G.Connect(I,I+1);
    G.Request(0,1,3);
    size_t MaxSeen=0; int Guard=0;
    while(G.Residents() && Guard++<1000000){ G.Drain(1); if(G.Residents()>MaxSeen) MaxSeen=G.Residents(); }
    const auto S=G.GetStats();
    std::printf("INFO B4 residents_max=%zu drained=%llu guard=%d last_mask=%u\n",MaxSeen,(unsigned long long)S.Drained,Guard,G.Mask(4999));
    Check(MaxSeen<=8 && S.MaxResidents<=8,"B4.deep_chain_bounded_8");
    Check(S.Drained==5000 && G.Mask(4999)==1,"B4.deep_chain_all_served");
  }
  // B5: wide fanout 5000, bound 32, plus 5000 external requests while full -> refused, no loss
  {
    FCascade G(4,11); G.Resize(6000); G.SetResidentBound(32);
    for(int I=1;I<5000;++I) G.Connect(0,I);
    G.Request(0,1,11);
    int Refused=0, Retried=0; std::deque<int32_t> Retry;
    for(int I=5000;I<6000;++I) if(!G.Request(I,1,11)){ ++Refused; Retry.push_back(I); }
    size_t MaxSeen=0; int Guard=0;
    while((G.Residents()||!Retry.empty()) && Guard++<2000000){
      G.Drain(16);
      if(G.Residents()>MaxSeen) MaxSeen=G.Residents();
      for(size_t K=0;K<Retry.size();){ if(G.Request(Retry[K],1,11)){ Retry.erase(Retry.begin()+K); ++Retried; } else ++K; }
    }
    const auto S=G.GetStats();
    bool All=true; for(int I=0;I<6000;++I) if(!G.Mask(I)) All=false;
    std::printf("INFO B5 residents_max=%zu refused=%d retried=%d drained=%llu guard=%d all_mask=%d\n",
      MaxSeen,Refused,Retried,(unsigned long long)S.Drained,Guard,int(All));
    Check(MaxSeen<=32 && S.MaxResidents<=32,"B5.wide_fanout_bounded_32");
    Check(All && Refused>0 && Retried==Refused,"B5.external_refusal_retry_no_loss");
  }
  // B6: duplicates / coalescing: same target twice, same key twice
  {
    FCascade G(4,13); G.Resize(16); G.SetResidentBound(2);
    G.Connect(0,1); G.Connect(0,1); G.Connect(0,2); G.Connect(0,3);
    G.Request(0,1,13);
    G.Request(0,1,13); // repeat
    Check(G.Missing()==1,"B6.missing_is_debt");
    while(G.Residents()) G.Drain(1);
    const auto S=G.GetStats();
    Check(S.Distinct==4 && S.Repeats==2,"B6.distinct_and_repeats_external_plus_duplicate_edge");
    Check(G.Mask(1)==1&&G.Mask(2)==1&&G.Mask(3)==1,"B6.all_targets_seen");
  }
  // B7: default OFF preserves legacy behaviour (cap 0 -> unbounded)
  {
    FCascade G(4,1); G.Resize(5000);
    Check(G.GetResidentBound()==0 && G.GetBacklogCap()==0,"B7.default_bound_off");
    int Ref=0; for(int I=0;I<5000;++I) if(!G.Request(I,1,1)) ++Ref;
    Check(Ref==0 && G.Backlog()==5000,"B7.default_unbounded");
  }
  // B8: deterministic replay: same stream -> same order twice
  {
    auto Run=[](){ FCascade G(4,17); G.Resize(300); G.SetResidentBound(12);
      for(int I=0;I<100;++I){ G.Connect(I,(I*7+1)%100); G.Connect(I,(I*13+3)%100); }
      std::mt19937 R(42);
      for(int K=0;K<500;++K){ int Id=int(R()%100); G.Request(Id,uint8_t(1<<(K%3)),17); }
      std::vector<int32_t> Order;
      while(G.Residents()) G.Drain(3,&Order);
      return Order; };
    auto A=Run(); auto B=Run();
    bool Same=A.size()==B.size() && std::equal(A.begin(),A.end(),B.begin());
    std::printf("INFO B8 order_len=%zu same=%d\n",A.size(),int(Same));
    Check(Same && !A.empty(),"B8.deterministic_replay_order");
  }
  // B9: peak RSS with resident bound: 200k requests, bound 64, 120k vertices
  {
    FCascade G(64,7); G.Resize(120000); G.SetResidentBound(64);
    std::mt19937 R(12345); std::set<int32_t> Oracle;
    for(int I=0;I<200000;++I){ int Id=int(R()%120000); Oracle.insert(Id); if(!G.Request(Id,uint8_t(1<<(I%8)),7)) { while(G.Residents()) G.Drain(64); G.Request(Id,uint8_t(1<<(I%8)),7); } }
    size_t MaxSeen=0;
    while(G.Residents()){ G.Drain(64); if(G.Residents()>MaxSeen) MaxSeen=G.Residents(); }
    const auto S=G.GetStats();
    bool All=true; for(auto Id:Oracle) if(!G.Mask(Id)) All=false;
    std::printf("INFO B9 oracle=%zu distinct=%llu drained=%llu residents_max=%zu stats_max=%llu missing=%llu all_mask=%d\n",
      Oracle.size(),(unsigned long long)S.Distinct,(unsigned long long)S.Drained,MaxSeen,(unsigned long long)S.MaxResidents,(unsigned long long)G.Missing(),int(All));
    Check(MaxSeen<=64 && S.MaxResidents<=64,"B9.200k_bounded_64");
    Check(All && S.Distinct==Oracle.size(),"B9.all_distinct_served_no_loss");
  }
  std::printf("TOTAL pass=%d fail=%d\n",Pass,Fail);
  return Fail?1:0;
}
