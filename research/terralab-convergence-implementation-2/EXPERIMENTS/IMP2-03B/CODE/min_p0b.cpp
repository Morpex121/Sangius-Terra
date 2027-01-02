#include "TerraWakeCascade.h"
#include <cstdio>
using TerraActivity::FCascade;
int main(){
  // smaller: 0 -> 1, 0 -> 2, 2 -> 0? try minimal 3 vertices bound 1
  FCascade G(4,99); G.Resize(3); G.SetResidentBound(1);
  G.Connect(0,1); G.Connect(0,2); G.Connect(2,0);
  G.Request(0,1,99); G.Request(2,2,99);
  int g=0; while((G.Residents()||G.Missing()) && g++<1000) G.Drain(1);
  std::printf("small bound=1 masks: %u %u %u drained=%llu missing=%llu\n",G.Mask(0),G.Mask(1),G.Mask(2),(unsigned long long)G.DrainedCount(),(unsigned long long)G.Missing());
  FCascade U(4,99); U.Resize(3); U.Connect(0,1); U.Connect(0,2); U.Connect(2,0);
  U.Request(0,1,99); U.Request(2,2,99);
  while(U.Backlog()) U.Drain(64);
  std::printf("small unbounded masks: %u %u %u\n",U.Mask(0),U.Mask(1),U.Mask(2));
  return 0;
}
