// IMP2-04C: exact B reproducers (from IMP2-03B) against integrated header.
#include "TerraWakeCascade.h"
#include <cstdio>
#include <string>
#include <vector>
#include <random>
using TerraActivity::FCascade;
int main(){
  // minimal V4 bound2
  {
    const int V=4,Bound=2; const std::pair<int,int> E[]={{0,1},{0,2},{1,3},{1,2},{3,0}};
    for(int Mode=0;Mode<2;++Mode){
      FCascade G(4,99); G.Resize(V); if(Mode==1) G.SetResidentBound(Bound);
      for(auto&e:E) G.Connect(e.first,e.second);
      bool r1=G.Request(1,2,99); int ref=0;
      bool r2=G.Request(0,1,99);
      while(!r2){ ++ref; while(G.Residents()) G.Drain(1); r2=G.Request(0,1,99); }
      int g=0; while((G.Residents()||G.Missing()||G.DeferredEdges()||G.ResumeDebtCount()) && g++<10000) G.Drain(4);
      std::printf("%s: r1=%d r2=%d refused=%d masks=%u,%u,%u,%u drained=%llu missing=%llu lostIncons=%llu deferred=%llu resume=%llu\n",
        Mode?"BOUNDED  ":"UNBOUNDED",int(r1),int(r2),ref,
        G.Mask(0),G.Mask(1),G.Mask(2),G.Mask(3),
        (unsigned long long)G.DrainedCount(),(unsigned long long)G.Missing(),
        (unsigned long long)G.CountLostOrInconsistent(),(unsigned long long)G.DeferredEdges(),(unsigned long long)G.ResumeDebtCount());
    }
  }
  // 5000 random same seeds 31337 as B
  {
    std::mt19937 R(31337);
    int Diffs=0,Tested=0,LostBits=0,ZeroRef=0,DrainedDiff=0,RepDiff=0;
    for(int T=0;T<5000;++T){
      int V=4+int(R()%12), Bound=1+int(R()%4);
      std::vector<std::pair<int,int>> E; int NE=1+int(R()%20);
      for(int i=0;i<NE;++i) E.push_back({int(R()%V),int(R()%V)});
      std::vector<std::pair<int,uint8_t>> Q; int NQ=1+int(R()%5);
      for(int i=0;i<NQ;++i) Q.push_back({int(R()%V),uint8_t(1u<<(R()%3))});
      FCascade A(4,7); A.Resize(V); A.SetResidentBound(Bound);
      FCascade B(4,7); B.Resize(V);
      for(auto&e:E){A.Connect(e.first,e.second);B.Connect(e.first,e.second);}
      int Ref=0;
      for(auto&q:Q){ int g=0; while(!A.Request(q.first,q.second,7)){ ++Ref; if(++g>1000) break; while(A.Residents()) A.Drain(1);} }
      for(auto&q:Q) B.Request(q.first,q.second,7);
      int g=0; while((A.Residents()||A.Missing()||A.DeferredEdges()||A.ResumeDebtCount()) && g++<200000) A.Drain(4);
      while(B.Backlog()) B.Drain(64);
      ++Tested;
      bool same=true;
      for(int i=0;i<V;++i) if(A.Mask(i)!=B.Mask(i)){ same=false; LostBits+=__builtin_popcount(unsigned(B.Mask(i)&~A.Mask(i))); }
      if(!same){ ++Diffs; if(Ref==0) ++ZeroRef; }
      if(A.DrainedCount()!=B.DrainedCount()) ++DrainedDiff;
      if(A.GetStats().Repeats!=B.GetStats().Repeats) ++RepDiff;
      if(A.CountLostOrInconsistent()!=0) { std::printf("BADINVAR T=%d\n",T); }
    }
    std::printf("differential: diffs=%d/%d (%.2f%%), lost_bit_instances=%d, diffs_with_zero_refusals=%d, drained_diff=%d/5000, repeats_diff=%d/5000\n",
      Diffs,Tested,100.0*Diffs/Tested,LostBits,ZeroRef,DrainedDiff,RepDiff);
  }
  // P1-1: DeferredEdges nonzero in 02C C1 scenario bound16 fanout200
  {
    FCascade G(4,5); G.Resize(256); G.SetResidentBound(16);
    for(int I=1;I<200;++I) G.Connect(0,I);
    G.Request(0,1,5);
    uint64_t MaxDef=0,MaxRes=0; int Steps=0;
    while((G.Residents()||G.DeferredEdges()||G.ResumeDebtCount()) && Steps++<100000){
      G.Drain(1); MaxDef=std::max(MaxDef,G.DeferredEdges()); MaxRes=std::max<uint64_t>(MaxRes,G.Residents()); }
    std::printf("P1-1: max_deferred=%llu max_residents=%llu steps=%d all_mask1=%d missing=%llu\n",
      (unsigned long long)MaxDef,(unsigned long long)MaxRes,Steps,int(G.Mask(199)==1),(unsigned long long)G.Missing());
  }
  // P1-2: false positive on re-admission
  {
    FCascade G(4,7); G.Resize(4); G.SetResidentBound(4);
    G.Request(0,1,7); while(G.Residents()) G.Drain(4);
    const uint64_t B0=G.CountLostOrInconsistent();
    G.Request(0,2,7);
    const uint64_t B1=G.CountLostOrInconsistent();
    std::printf("P1-2: after_serve=%llu after_readmit=%llu missing=%llu mask0=%u\n",
      (unsigned long long)B0,(unsigned long long)B1,(unsigned long long)G.Missing(),unsigned(G.Mask(0)));
  }
  // P1-3: resume debt aged
  {
    FCascade G(4,11); G.Resize(32); G.SetResidentBound(1);
    for(int i=1;i<10;++i) G.Connect(0,i);
    G.Request(0,1,11);
    uint64_t MaxTick=0,MaxSeq=0;
    for(int S=0;S<50;++S){ G.Drain(1); MaxTick=std::max(MaxTick,G.OldestPendingAgeTicks()); MaxSeq=std::max(MaxSeq,G.OldestPendingAgeSeq()); }
    std::printf("P1-3: max_ticks=%llu max_seq=%llu deferred=%llu resume=%llu missing=%llu\n",
      (unsigned long long)MaxTick,(unsigned long long)MaxSeq,(unsigned long long)G.DeferredEdges(),(unsigned long long)G.ResumeDebtCount(),(unsigned long long)G.Missing());
  }
  // P1-4: work per drain (services vs accepted)
  {
    FCascade G(4,13); G.Resize(200); G.SetResidentBound(64); G.SetServiceBudgetCap(1);
    for(int i=1;i<100;++i) G.Connect(0,i);
    for(int i=1;i<100;++i) for(int j=100;j<160;++j) G.Connect(i,j);
    G.Request(0,1,13);
    int Guard=0;
    while((G.Residents()||G.DeferredEdges()||G.ResumeDebtCount()) && Guard++<100000) G.Drain(64);
    std::printf("P1-4: max_services=%llu max_accepted_per_drain=%llu guard=%d\n",
      (unsigned long long)G.MaxDrainedPerDrain(),(unsigned long long)G.MaxAcceptedPerDrain(),Guard);
  }
  return 0;
}
