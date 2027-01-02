#include "TerraWakeCascade.h"
#include <cstdio>
using TerraActivity::FCascade;
int main(){
  // with retry on refusal (legitimate backpressure)
  FCascade G(4,99); G.Resize(3); G.SetResidentBound(1);
  G.Connect(0,1); G.Connect(0,2); G.Connect(2,0);
  std::printf("req0=%d\n",int(G.Request(0,1,99)));
  int refused=0;
  while(!G.Request(2,2,99)){ ++refused; while(G.Residents()) G.Drain(1); }
  std::printf("refused_before_accept=%d\n",refused);
  int g=0; while((G.Residents()||G.Missing()) && g++<1000) G.Drain(1);
  std::printf("bound=1 masks: %u %u %u drained=%llu missing=%llu ref=%llu\n",
    G.Mask(0),G.Mask(1),G.Mask(2),(unsigned long long)G.DrainedCount(),(unsigned long long)G.Missing(),
    (unsigned long long)G.GetStats().RefusedBackpressure);
  FCascade U(4,99); U.Resize(3); U.Connect(0,1); U.Connect(0,2); U.Connect(2,0);
  U.Request(0,1,99); U.Request(2,2,99);
  while(U.Backlog()) U.Drain(64);
  std::printf("unbounded masks: %u %u %u drained=%llu\n",U.Mask(0),U.Mask(1),U.Mask(2),(unsigned long long)U.DrainedCount());
  return 0;
}
