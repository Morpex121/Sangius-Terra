#include "TerraWakeCascade.h"
#include <cstdio>
#include <algorithm>
using TerraActivity::FCascade;
int main(){
  // clean: bound 64, budget 1, fanout 1000 -> how many Enqueue (Request count) per Drain?
  FCascade G(4,5); G.Resize(2000); G.SetResidentBound(64); G.SetServiceBudgetCap(1);
  for(int i=1;i<1000;++i) G.Connect(0,i);
  G.Request(0,1,5);
  uint64_t MaxWork=0, MaxDrained=0; int Guard=0;
  while((G.Residents()||G.Missing()) && Guard++<100000){
    uint64_t R0=G.GetStats().Requests, D0=G.DrainedCount();
    G.Drain(64);
    MaxWork=std::max(MaxWork,G.GetStats().Requests-R0);
    MaxDrained=std::max(MaxDrained,G.DrainedCount()-D0);
  }
  std::printf("bound=64 budgetCap=1 fanout1000: max_services_per_drain=%llu max_enqueue_work_per_drain=%llu drained=%llu\n",
    (unsigned long long)MaxDrained,(unsigned long long)MaxWork,(unsigned long long)G.DrainedCount());
  // with budgetCap 0 (caller budget) and Budget=1
  FCascade H(4,5); H.Resize(2000); H.SetResidentBound(64);
  for(int i=1;i<1000;++i) H.Connect(0,i);
  H.Request(0,1,5);
  uint64_t MW=0,MD=0; Guard=0;
  while((H.Residents()||H.Missing()) && Guard++<100000){
    uint64_t R0=H.GetStats().Requests, D0=H.DrainedCount();
    H.Drain(1);
    MW=std::max(MW,H.GetStats().Requests-R0); MD=std::max(MD,H.DrainedCount()-D0);
  }
  std::printf("bound=64 Drain(1): max_services_per_drain=%llu max_enqueue_work_per_drain=%llu\n",
    (unsigned long long)MD,(unsigned long long)MW);
  return 0;
}
