#include "TerraWakeCascade.h"
#include <cstdio>
using TerraActivity::FCascade;
int main(){
  // vertex 0 -> 1..4, bound 2. after Drain(1): served 0, admits 1,2 (full), cursor=2, ResumeList={0}
  FCascade G(4,9); G.Resize(6); G.SetResidentBound(2);
  for(int i=1;i<=4;++i) G.Connect(0,i);
  G.Request(0,1,9);
  G.Drain(1);
  std::printf("after drain1: res=%zu missing=%llu m1=%u m2=%u m3=%u m4=%u seq=%llu ticks=%llu\n",
    G.Residents(),(unsigned long long)G.Missing(),G.Mask(1),G.Mask(2),G.Mask(3),G.Mask(4),
    (unsigned long long)G.Sequence(),(unsigned long long)G.ServiceTicks());
  G.Drain(1);
  std::printf("after drain2: res=%zu missing=%llu m1=%u m2=%u m3=%u m4=%u\n",
    G.Residents(),(unsigned long long)G.Missing(),G.Mask(1),G.Mask(2),G.Mask(3),G.Mask(4));
  // now request vertex 0 again with bit 2 while its resume is pending
  G.Request(0,2,9);
  std::printf("after readmit: res=%zu missing=%llu m0=%u\n",G.Residents(),(unsigned long long)G.Missing(),G.Mask(0));
  int g=0; while(G.Residents() && g++<100) G.Drain(1);
  std::printf("final: res=%zu missing=%llu m0=%u m1=%u m2=%u m3=%u m4=%u drained=%llu\n",
    G.Residents(),(unsigned long long)G.Missing(),G.Mask(0),G.Mask(1),G.Mask(2),G.Mask(3),G.Mask(4),(unsigned long long)G.DrainedCount());
  return 0;
}
