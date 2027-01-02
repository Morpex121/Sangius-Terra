#include "TerraWakeCascade.h"
#include <cstdio>
#include <vector>
#include <algorithm>
using TerraActivity::FCascade;
int main(){
  const int N=200000;
  FCascade G(4,21); G.Resize(N+1); G.SetResidentBound(64);
  for(int I=1;I<=N;++I) G.Connect(0,I);
  G.Request(0,1,21);
  uint64_t MaxDef=0,MaxRes=0; int Steps=0;
  while((G.Residents()||G.DeferredEdges()||G.ResumeDebtCount()) && Steps++<2000000){ G.Drain(64); MaxDef=std::max(MaxDef,G.DeferredEdges()); MaxRes=std::max<uint64_t>(MaxRes,G.Residents()); }
  bool All=true; for(int I=0;I<=N;++I) if(G.Mask(I)!=1) All=false;
  std::printf("200k: steps=%d all=%d missing=%llu bad=%llu max_res=%llu max_def=%llu drained=%llu max_services=%llu max_accepted_per_drain=%llu\n",
    Steps,int(All),(unsigned long long)G.Missing(),(unsigned long long)G.CountLostOrInconsistent(),
    (unsigned long long)MaxRes,(unsigned long long)MaxDef,(unsigned long long)G.DrainedCount(),
    (unsigned long long)G.MaxDrainedPerDrain(),(unsigned long long)G.MaxAcceptedPerDrain());
  return (All&&G.Missing()==0&&G.CountLostOrInconsistent()==0&&MaxRes<=64)?0:1;
}
