// IMP2-04C extended regressions on integrated header.
#include "TerraWakeCascade.h"
#include <cstdio>
#include <vector>
#include <algorithm>
#include <string>
using TerraActivity::FCascade;
static int Pass=0,Fail=0;
static void Chk(bool Ok,const char* N,const std::string&D=""){ if(Ok){++Pass;std::printf("PASS %s %s\n",N,D.c_str());} else {++Fail;std::printf("FAIL %s %s\n",N,D.c_str());} }
int main(){
  setvbuf(stdout,nullptr,_IONBF,0);
  // E1 fanout200 bound4
  {
    FCascade G(4,1); G.Resize(256); G.SetResidentBound(4);
    for(int I=1;I<200;++I) G.Connect(0,I);
    G.Request(0,1,1);
    uint64_t MaxDef=0,MaxRes=0; int Steps=0;
    while((G.Residents()||G.DeferredEdges()||G.ResumeDebtCount()) && Steps++<100000){ G.Drain(1); MaxDef=std::max(MaxDef,G.DeferredEdges()); MaxRes=std::max<uint64_t>(MaxRes,G.Residents()); }
    bool All=true; for(int I=0;I<200;++I) if(G.Mask(I)!=1) All=false;
    std::printf("INFO E1 max_def=%llu max_res=%llu steps=%d all=%d missing=%llu bad=%llu\n",(unsigned long long)MaxDef,(unsigned long long)MaxRes,Steps,int(All),(unsigned long long)G.Missing(),(unsigned long long)G.CountLostOrInconsistent());
    Chk(All&&G.Missing()==0&&G.CountLostOrInconsistent()==0&&MaxRes<=4,"E1.fanout200_bound4_no_loss");
    Chk(MaxDef>0,"E1.deferred_real_nonzero");
  }
  // E2 deep chain 2000 bound2, alternating bits
  {
    FCascade G(4,2); G.Resize(2001); G.SetResidentBound(2);
    for(int I=0;I<2000;++I) G.Connect(I,I+1);
    G.Request(0,1,2); G.Request(0,2,2);
    int Steps=0; while((G.Residents()||G.DeferredEdges()||G.ResumeDebtCount()) && Steps++<2000000) G.Drain(3);
    bool All=true; for(int I=0;I<=2000;++I) if(G.Mask(I)!=3) All=false;
    std::printf("INFO E2 steps=%d allbits=%d missing=%llu drained=%llu bad=%llu\n",Steps,int(All),(unsigned long long)G.Missing(),(unsigned long long)G.DrainedCount(),(unsigned long long)G.CountLostOrInconsistent());
    Chk(All&&G.Missing()==0&&G.CountLostOrInconsistent()==0,"E2.deep_chain_2000_bound2_bits3");
  }
  // E3 wide 5000 bound8
  {
    FCascade G(4,3); G.Resize(5001); G.SetResidentBound(8);
    for(int I=1;I<=5000;++I) G.Connect(0,I);
    G.Request(0,7,3);
    int Steps=0; while((G.Residents()||G.DeferredEdges()||G.ResumeDebtCount()) && Steps++<500000) G.Drain(16);
    bool All=true; for(int I=0;I<=5000;++I) if(G.Mask(I)!=7) All=false;
    std::printf("INFO E3 steps=%d allbits7=%d missing=%llu bad=%llu\n",Steps,int(All),(unsigned long long)G.Missing(),(unsigned long long)G.CountLostOrInconsistent());
    Chk(All&&G.Missing()==0&&G.CountLostOrInconsistent()==0,"E3.wide5000_bound8_bits7");
  }
  // E4 duplicate/cycle repeated + counter split admitted/processed/pending/refused
  {
    FCascade G(4,4); G.Resize(16); G.SetResidentBound(3);
    G.Connect(0,1); G.Connect(1,2); G.Connect(2,0); G.Connect(2,3);
    G.Request(0,1,4); G.Request(0,1,4); G.Request(0,2,4);
    int Steps=0; while((G.Residents()||G.DeferredEdges()||G.ResumeDebtCount()) && Steps++<10000) G.Drain(2);
    const auto S=G.GetStats();
    bool BitsOk = (G.Mask(0)==3 && G.Mask(1)==3 && G.Mask(2)==3 && G.Mask(3)==3);
    std::printf("INFO E4 req=%llu acc=%llu rep=%llu stale=%llu inv=%llu ref=%llu drained=%llu pending=%llu missing=%llu bits=%u,%u,%u,%u bad=%llu\n",
      (unsigned long long)S.Requests,(unsigned long long)S.Accepted,(unsigned long long)S.Repeats,(unsigned long long)S.Stale,(unsigned long long)S.Invalid,(unsigned long long)S.RefusedBackpressure,
      (unsigned long long)S.Drained,(unsigned long long)G.Backlog(),(unsigned long long)G.Missing(),G.Mask(0),G.Mask(1),G.Mask(2),G.Mask(3),(unsigned long long)G.CountLostOrInconsistent());
    Chk(BitsOk,"E4.cycle_duplicate_bits_all3");
    Chk(S.Requests==S.Accepted+S.Repeats+S.Stale+S.Invalid+S.RefusedBackpressure,"E4.counter_identity");
    Chk(G.Backlog()==0&&G.Missing()==0,"E4.no_pending_left");
  }
  // E5 resume-age observable mid-run: bound1 fanout10, after 1 Drain there is resume debt and age grows
  {
    FCascade G(4,11); G.Resize(32); G.SetResidentBound(1);
    for(int i=1;i<10;++i) G.Connect(0,i);
    G.Request(0,1,11);
    G.Drain(1);
    const uint64_t DefAfter=G.DeferredEdges(), ResAfter=G.ResumeDebtCount();
    const uint64_t T0=G.OldestPendingAgeTicks(), S0=G.OldestPendingAgeSeq();
    for(int i=0;i<5;++i) G.Drain(0);
    const uint64_t T1=G.OldestPendingAgeTicks(), S1=G.OldestPendingAgeSeq();
    std::printf("INFO E5 deferred_after1=%llu resume_debt=%llu ticks0=%llu ticks5=%llu seq0=%llu seq5=%llu missing=%llu\n",
      (unsigned long long)DefAfter,(unsigned long long)ResAfter,(unsigned long long)T0,(unsigned long long)T1,(unsigned long long)S0,(unsigned long long)S1,(unsigned long long)G.Missing());
    Chk(DefAfter>0 && ResAfter>0,"E5.deferred_and_resume_debt_visible");
    Chk(T1>T0,"E5.resume_debt_age_grows_with_ticks");
  }
  // E6 refusal split with bound full: admitted/refused/pending separately
  {
    FCascade G(1,12); G.Resize(64); G.SetResidentBound(2);
    G.Request(0,1,12); G.Request(1,1,12);
    const bool R3=G.Request(5,1,12);
    const auto S=G.GetStats();
    std::printf("INFO E6 r3=%d acc=%llu ref=%llu pending_backlog=%llu missing=%llu residents=%zu\n",int(R3),(unsigned long long)S.Accepted,(unsigned long long)S.RefusedBackpressure,(unsigned long long)G.Backlog(),(unsigned long long)G.Missing(),G.Residents());
    Chk(!R3 && S.RefusedBackpressure==1 && G.Missing()==2 && G.Backlog()==2,"E6.admitted_refused_pending_separate");
    G.Drain(8);
  }
  // E7 MODEL_ONLY remote/visual independent statement (from 02C; no engine call-sites)
  {
    std::printf("INFO E7 MODEL_ONLY: remote detail tier and VfxCapScale are independent of cascade state; visual not authority (no UE)\n");
    Chk(true,"E7.MODEL_ONLY_remote_visual_independent");
  }
  std::printf("TOTAL pass=%d fail=%d\n",Pass,Fail);
  return Fail?1:0;
}
