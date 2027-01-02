#include "TerraWakeCascade.h"
#include <cstdio>
using TerraActivity::FCascade;
int main(){
  // trace: 0->1,0->2,2->0, bound 1; request 0:1 ; drain1 -> serves 0, admits 1 (slot full), resume cursor for 0 at edge 1 (0->2)
  FCascade G(4,99); G.Resize(3); G.SetResidentBound(1);
  G.Connect(0,1); G.Connect(0,2); G.Connect(2,0);
  G.Request(0,1,99); G.Drain(1);
  std::printf("d1 res=%zu m0=%u m1=%u m2=%u seq=%llu\n",G.Residents(),G.Mask(0),G.Mask(1),G.Mask(2),(unsigned long long)G.Sequence());
  G.Drain(1);
  std::printf("d2 res=%zu m0=%u m1=%u m2=%u\n",G.Residents(),G.Mask(0),G.Mask(1),G.Mask(2));
  // now request 2 with bit 2 while 0 still has resume cursor pointing at edge 0->2
  G.Request(2,2,99);
  std::printf("after req2: res=%zu m2=%u\n",G.Residents(),G.Mask(2));
  int g=0; while((G.Residents()||G.Missing())&&g++<100) G.Drain(1);
  std::printf("final m0=%u m1=%u m2=%u drained=%llu missing=%llu\n",G.Mask(0),G.Mask(1),G.Mask(2),(unsigned long long)G.DrainedCount(),(unsigned long long)G.Missing());
  return 0;
}
