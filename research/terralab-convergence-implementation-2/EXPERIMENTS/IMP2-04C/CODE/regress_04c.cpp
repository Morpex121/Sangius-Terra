
#include "TerraWakeCascade.h"
#include <cstdio>
#include <set>
#include <random>
#include <vector>
#include <algorithm>
int main(){
  int pass=0,fail=0;
  // 200k workload, oracle set, Missing==debt during and after
  {
    TerraActivity::FCascade G(64,7); G.Resize(120000);
    std::mt19937 R(12345); std::set<int32_t> Oracle;
    std::vector<std::pair<int32_t,uint8_t>> S; S.reserve(200000);
    for(int I=0;I<60000;++I) S.push_back({int32_t(R()%1000),uint8_t(1<<(I%8))});
    for(int I=0;I<140000;++I) S.push_back({int32_t(R()%120000),uint8_t(1<<(I%8))});
    for(auto&P:S){ Oracle.insert(P.first); G.Request(P.first,P.second,7); }
    const auto St=G.GetStats();
    bool ok = St.Requests==200000 && St.Distinct==Oracle.size() && G.Backlog()==Oracle.size()
           && G.Missing()==Oracle.size() && St.Requests==St.Accepted+St.Repeats+St.Stale+St.Invalid+St.RefusedBackpressure;
    std::printf("%s N200k requests=%llu distinct=%llu oracle=%zu backlog=%zu missing=%llu\n", ok?"PASS":"FAIL",
      (unsigned long long)St.Requests,(unsigned long long)St.Distinct,Oracle.size(),G.Backlog(),(unsigned long long)G.Missing());
    ok?++pass:++fail;
    while(G.Backlog()) G.Drain(4096);
    bool all=true; for(auto Id:Oracle) if(!G.Mask(Id)) all=false;
    bool ok2 = G.Missing()==0 && all;
    std::printf("%s N200k_drained missing=%llu all_seen=%d\n", ok2?"PASS":"FAIL",(unsigned long long)G.Missing(),int(all));
    ok2?++pass:++fail;
  }
  // invariant fuzz including re-admission, cascade, shrink, stale, invalid, repeats
  {
    TerraActivity::FCascade G(4,9); G.Resize(32);
    for(int I=0;I<31;++I) G.Connect(I,I+1);
    std::mt19937 R(77); uint64_t viol=0;
    for(int I=0;I<60000;++I){
      int id=int(R()%32); uint8_t m=uint8_t(1<<(R()%8)); uint64_t gen = (R()%10==0)?8:9;
      G.Request(id,m,gen);
      if(I%97==0){ G.Drain(R()%8); if(R()%50==0) G.Resize(16); if(R()%60==0) G.Resize(32); }
      const auto&S=G.GetStats();
      if(S.Requests!=S.Accepted+S.Repeats+S.Stale+S.Invalid+S.RefusedBackpressure) ++viol;
      if(G.Missing()>G.Backlog()) ++viol;
      if(G.Missing()>S.Distinct) ++viol;
    }
    while(G.Backlog()) G.Drain(64);
    const auto&S=G.GetStats();
    bool ok = viol==0 && G.Missing()==0 && S.Requests==S.Accepted+S.Repeats+S.Stale+S.Invalid+S.RefusedBackpressure;
    std::printf("%s fuzz_req=%llu acc=%llu rep=%llu stale=%llu inv=%llu ref=%llu shr=%llu viol=%llu missing_end=%llu\n", ok?"PASS":"FAIL",
      (unsigned long long)S.Requests,(unsigned long long)S.Accepted,(unsigned long long)S.Repeats,(unsigned long long)S.Stale,
      (unsigned long long)S.Invalid,(unsigned long long)S.RefusedBackpressure,(unsigned long long)S.RefusedShrink,
      (unsigned long long)viol,(unsigned long long)G.Missing());
    ok?++pass:++fail;
  }
  // default no cap: external never refused, GetBacklogCap==0
  {
    TerraActivity::FCascade G(4,1); G.Resize(5000); int ref=0;
    for(int I=0;I<5000;++I) if(!G.Request(I,1,1)) ++ref;
    bool ok = ref==0 && G.GetBacklogCap()==0 && G.Backlog()==5000;
    std::printf("%s default_cap_unbounded refused=%d cap=%zu backlog=%zu\n", ok?"PASS":"FAIL",ref,G.GetBacklogCap(),G.Backlog());
    ok?++pass:++fail;
  }
  // FIFO order preserved
  {
    TerraActivity::FCascade G(1,1); G.Resize(64);
    for(int I=0;I<32;++I) G.Request(I,1,1);
    std::vector<int32_t> O; while(G.Backlog()) G.Drain(1,&O);
    bool ok=O.size()==32; for(size_t I=0;I<O.size();++I) if(O[I]!=int32_t(I)) ok=false;
    std::printf("%s fifo_order_exact\n", ok?"PASS":"FAIL"); ok?++pass:++fail;
  }
  std::printf("TOTAL pass=%d fail=%d\n",pass,fail); return fail?1:0;
}
