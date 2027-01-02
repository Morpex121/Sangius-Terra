#include "TerraWakeCascade.h"
#include <cstdio>
#include <vector>
#include <string>
using TerraActivity::FCascade;
int main(){
  // minimal: chain where a vertex is re-admitted with a new bit while its resume cursor is set
  {
    FCascade G(4,9); G.Resize(4); G.SetResidentBound(1);
    G.Connect(0,1); G.Connect(0,2); G.Connect(2,0);
    G.Request(0,1,9);
    int g=0; while(G.Residents() && g++<1000) G.Drain(1);
    std::printf("caseA bound=1: m0=%u m1=%u m2=%u drained=%llu res=%zu\n",G.Mask(0),G.Mask(1),G.Mask(2),(unsigned long long)G.DrainedCount(),G.Residents());
    FCascade U(4,9); U.Resize(4); U.Connect(0,1); U.Connect(0,2); U.Connect(2,0);
    U.Request(0,1,9); while(U.Backlog()) U.Drain(64);
    std::printf("caseA unbounded: m0=%u m1=%u m2=%u drained=%llu\n",U.Mask(0),U.Mask(1),U.Mask(2),(unsigned long long)U.DrainedCount());
  }
  // second: simple fanout with bound 1, check all served
  {
    FCascade G(4,9); G.Resize(6); G.SetResidentBound(1);
    G.Connect(0,1); G.Connect(0,2); G.Connect(0,3);
    G.Request(0,1,9);
    int g=0; while(G.Residents() && g++<1000) G.Drain(1);
    std::printf("caseB bound=1 fanout3: m1=%u m2=%u m3=%u drained=%llu res=%zu\n",G.Mask(1),G.Mask(2),G.Mask(3),(unsigned long long)G.DrainedCount(),G.Residents());
  }
  // third: bound 2 with a vertex whose resume is active then re-admitted
  {
    FCascade G(4,9); G.Resize(6); G.SetResidentBound(2);
    for(int i=1;i<=4;++i) G.Connect(0,i);
    G.Connect(3,0);
    G.Request(0,1,9);
    int g=0; while(G.Residents() && g++<1000) G.Drain(1);
    std::printf("caseC bound=2: m0=%u m1=%u m2=%u m3=%u m4=%u drained=%llu res=%zu\n",G.Mask(0),G.Mask(1),G.Mask(2),G.Mask(3),G.Mask(4),(unsigned long long)G.DrainedCount(),G.Residents());
    FCascade U(4,9); U.Resize(6); for(int i=1;i<=4;++i) U.Connect(0,i); U.Connect(3,0);
    U.Request(0,1,9); while(U.Backlog()) U.Drain(64);
    std::printf("caseC unbounded: m0=%u m1=%u m2=%u m3=%u m4=%u\n",U.Mask(0),U.Mask(1),U.Mask(2),U.Mask(3),U.Mask(4));
  }
  return 0;
}
